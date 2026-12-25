// Rome Remastered's object motion (src/games/twromeremastered/unit_motion.hpp and its shaders) on the GPU: the game's own soldier,
// banner and grass shaders (argv[1]: their folder, not in the repository) draw into a depth prepass through the callbacks in the
// add-on's order (dlaa.hpp OnMovingDraw between the shader mod's on_draw and on_drawn), and the motion target is compared with a
// reference: the same game shaders streamed out twice, with this frame's inputs and with last frame's put in this frame's order; the
// card says which triangle and which place in it a pixel shows (CardPlaces), the processor reckons its motion in doubles.
// 1 the game's pixels all have our texel, and the soldiers' depth, which our shaders lay down, is the game's in every bit; 2 / 3
// every soldier's own last place, among shuffled, gone, new, changed and doubled ones; 4 all still: 0; 5 still soldiers:
// aa_dlaa_prepare's camera motion; 6 a wall in front; 7 grass; 8 banners; 9 bindings, the debug layer; 10 tables that shrink, grow
// and are written twice; the row off; the device gone.
// argv[3]: a planted fault (Fault below), the run must then fail; "cost": 9's times alone, without the debug layer.
#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twromeremastered/dlaa.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

// utils/settings.hpp's (the graphics page's modules through dlaa.hpp)
extern "C" __declspec(dllexport) const char* const NAME = "Rome Remastered motion test";

using Microsoft::WRL::ComPtr;
namespace dlaa = twromeremastered::dlaa;
namespace unit = twromeremastered::unit_motion;
namespace action = renodx::utils::command_action;
namespace uploads = talesofarise::dlss::constants;

static int failures = 0;
static void Check(bool good, const std::string& text) {
  std::printf("%s %s\n", (good ? "ok  " : "FAIL"), text.c_str());
  if (!good) ++failures;
}
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
  std::printf("log: %s\n", message);
}

static std::string fault;
static bool Fault(const char* name) { return fault == name; }

using Rows = std::array<float, 16>;

static mock::Device mock_device;
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11DeviceContext1> context1;
static ComPtr<ID3D11InfoQueue> messages;
static std::string shader_folder;
static mock::CommandList list;

static std::vector<uint8_t> GameCode(uint32_t hash, const char* stage) {
  std::ifstream file(shader_folder + std::format("\\0x{:08X}.{}_5_0.cso", hash, stage), std::ios::binary);
  std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)), {});
  REQUIRE(!code.empty());
  return code;
}

// The add-on's shader text with a planted fault, compiled here in its place.
struct Edit {
  const char* fault;
  const char* file;    // the text it is in
  const char* from;
  const char* to;
};
constexpr Edit EDITS[] = {
    {"turn_regrouped", "motion_unit.hlsli", "m00 = -s.z + m00;\n  m00 = -s.w + m00;", "m00 = -(s.z + s.w) + m00;"},
    {"row_number", "motion_common.hlsli", "return uint4(record.scale, record.dirt);", "return uint4(row, 0u, 0u, 0u);"},
    {"mesh_not_asked", "motion_unit.hlsli", "if (entry.mesh == g_mesh) {", "if (true) {"},
    {"list_ignored", "motion_unit_entries.cs_5_0.hlsl", "  SoldierEntry entry;\n  entry.row = soldier.x + unit.first_row;", "  SoldierEntry entry;\n  entry.row = index;"},
    {"upload_ignored", "motion_unit_entries.cs_5_0.hlsl", "(unit.known != 0u) ? unit.rows : t_draw_constants[draw]", "t_draw_constants[draw]"},
    {"noise_left_out", "motion_unit_pixel.hlsli", "if (shown < sign(shown) * noise || shown == 0.f) discard;", ""},
    {"cut_left_out", "motion_unit_pixel.hlsli", "      if (0.5f >= t_colour.Sample(s_colour, pixel.texcoord).w) discard;", ""},
    {"twins_kept", "motion_unit_entries.cs_5_0.hlsl", "if (twin) {", "if (false) {"},
    {"last_row_off", "motion_unit.hlsli", "t_last_matrices[entry.row]);", "t_last_matrices[entry.row + 1u]);"},
    {"depth_not_compared", "motion.hlsli", "return abs(abs(motion_depth) - depth) <= 3.999358e-6f;", "return true;"},
    {"wind_now", "motion_grass.hlsli", "return all(g_grass[1] == g_last_grass[1])", "return true || all(g_grass[1] == g_last_grass[1])"},
    {"given_twice", "motion_banner_match.cs_5_0.hlsl", "    s_last_free[taken] = 0u;\n", ""},
    {"colour_not_asked", "motion_banner_match.cs_5_0.hlsl", " && all(s_colour[banner] == s_last_colour[last])", ""},
    {"cloth_now", "motion_banner.vs_5_0.hlsl", "(vertex.vertex < last.cloth_count)", "(false)"},
};
static std::string source_folder;
static bool edited = false;
struct Include : ID3DInclude {
  static std::string Text(std::string name) {
    const bool shared = name.starts_with("../twattila/");
    name = name.substr(name.find_last_of('/') + 1);
    std::ifstream file(source_folder + "\\src\\games\\" + (shared ? "twattila\\" : "twromeremastered\\") + name);
    if (!file) file.open(source_folder + "\\src\\games\\twattila\\" + name);
    REQUIRE(static_cast<bool>(file));
    std::string text((std::istreambuf_iterator<char>(file)), {});
    std::erase(text, '\r');
    for (const auto& edit : EDITS) {
      if (!Fault(edit.fault) || name != edit.file) continue;
      const size_t at = text.find(edit.from);
      REQUIRE(at != std::string::npos);
      text.replace(at, std::strlen(edit.from), edit.to);
      edited = true;
    }
    return text;
  }
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) noexcept override {
    const std::string text = Text(name);
    auto* copy = new char[text.size()];
    std::memcpy(copy, text.data(), text.size());
    *data = copy;
    *bytes = static_cast<UINT>(text.size());
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID data) noexcept override {
    delete[] static_cast<const char*>(data);
    return S_OK;
  }
};
static ComPtr<ID3DBlob> Compile(const std::string& name, const char* target) {
  const std::string text = Include::Text(name);
  Include include;
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), name.c_str(), nullptr, &include, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    REQUIRE(false);
  }
  return code;
}

static ComPtr<ID3D11Buffer> MakeBuffer(const void* data, size_t bytes, UINT bind, UINT stride = 0, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes),
                                  .Usage = usage,
                                  .BindFlags = bind,
                                  .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? UINT{D3D11_CPU_ACCESS_WRITE} : 0u),
                                  .MiscFlags = (stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u),
                                  .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &initial : nullptr), buffer.GetAddressOf())));
  return buffer;
}
struct Structured {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> view;
};
template <typename T>
static Structured MakeStructured(const std::vector<T>& rows, UINT stride = sizeof(T)) {
  Structured made = {.buffer = MakeBuffer(rows.data(), rows.size() * sizeof(T), D3D11_BIND_SHADER_RESOURCE, stride)};
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(made.buffer.Get(), nullptr, made.view.GetAddressOf())));
  return made;
}
template <typename T>
static std::vector<T> ReadBuffer(ID3D11Buffer* buffer, size_t count) {
  return twattila::frame_trace::ReadBuffer<T>(context.Get(), buffer, 0, static_cast<UINT>(count));
}
template <typename T>
static std::vector<T> ReadTexture(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> result(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) std::memcpy(&result[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(T));
  context->Unmap(staging.Get(), 0);
  return result;
}
static float Half(uint32_t value) {
  const uint32_t sign = (value & 0x8000u) << 16;
  const int exponent = static_cast<int>((value >> 10) & 31u);
  const float magnitude = (exponent == 0) ? std::ldexp(static_cast<float>(value & 1023u), -24) : std::ldexp(static_cast<float>((value & 1023u) + 1024u), exponent - 25);
  return sign != 0 ? -magnitude : magnitude;
}

// ---- the frame -----------------------------------------------------------------------------------------------------------
static UINT width = 1920;
static UINT height = 1080;
static ComPtr<ID3D11Texture2D> depth_texture;
static ComPtr<ID3D11DepthStencilView> depth_target;
static ComPtr<ID3D11ShaderResourceView> depth_view;
static ComPtr<ID3D11Buffer> camera_buffer;
static ComPtr<ID3D11DepthStencilState> depth_write;
static ComPtr<ID3D11RasterizerState> no_cull;
static ComPtr<ID3D11PixelShader> game_pixel;  // a cut-out for banners and grass
static ComPtr<ID3D11BlendState> no_colour;     // the prepass writes none

static void MakeTargets() {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS, .SampleDesc = {.Count = 1},
                                     .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, depth_texture.ReleaseAndGetAddressOf())));
  const D3D11_DEPTH_STENCIL_VIEW_DESC target = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth_texture.Get(), &target, depth_target.ReleaseAndGetAddressOf())));
  const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(depth_texture.Get(), &view, depth_view.ReleaseAndGetAddressOf())));
}

// A camera as the game uploads it: view rows, projection rows, their product (v x rows); near 1, far 25,000.
struct View {
  std::array<float, 48> rows = {};
};
static View MakeView(double x, double y, double z, double yaw, double pitch) {
  const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
  const double right[3] = {cy, 0, -sy};
  const double up[3] = {sy * sp, cp, cy * sp};
  const double forward[3] = {sy * cp, -sp, cy * cp};
  std::array<double, 16> view = {};
  for (int axis = 0; axis < 3; ++axis) {
    view[(axis * 4) + 0] = right[axis];
    view[(axis * 4) + 1] = up[axis];
    view[(axis * 4) + 2] = forward[axis];
  }
  const double eye[3] = {x, y, z};
  for (int column = 0; column < 3; ++column) {
    for (int axis = 0; axis < 3; ++axis) view[12 + column] -= eye[axis] * view[(axis * 4) + column];
  }
  view[15] = 1;
  const double scale = 1.9209821;
  std::array<double, 16> projection = {scale * height / width, 0, 0, 0, 0, scale, 0, 0, 0, 0, 25000. / 24999., 1, 0, 0, -25000. / 24999., 0};
  View made;
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      double product = 0;
      for (int k = 0; k < 4; ++k) product += view[(row * 4) + k] * projection[(k * 4) + column];
      made.rows[(row * 4) + column] = static_cast<float>(view[(row * 4) + column]);
      made.rows[16 + (row * 4) + column] = static_cast<float>(projection[(row * 4) + column]);
      made.rows[32 + (row * 4) + column] = static_cast<float>(product);
    }
  }
  return made;
}
static Rows ViewProjection(const View& view) {
  Rows rows;
  std::copy_n(view.rows.begin() + 32, 16, rows.begin());
  return rows;
}

static View current_view;
static View last_view;
static std::array<float, 2> jitter;  // y up

// The present and the next frame's camera, through the add-on's own camera hook.
static void BeginFrame(const View& view, const std::array<float, 2>& frame_jitter) {
  auto& state = dlaa::internal::state;
  state.previous_view_projection = ViewProjection(current_view);
  state.evaluated_frame = state.frame;  // the upscaler ran
  ++state.frame;
  state.display = {width, height};
  state.jitter = frame_jitter;
  jitter = frame_jitter;
  last_view = current_view;
  current_view = view;
  auto upload = view.rows;
  dlaa::internal::JitterCamera(upload.data());
  REQUIRE(state.camera.frame == state.frame);
  camera_buffer = MakeBuffer(upload.data(), sizeof(upload), D3D11_BIND_CONSTANT_BUFFER);
  if (Fault("jitter_in_now")) state.camera.view_projection = state.camera.jittered_view_projection;
  if (Fault("last_is_now")) state.previous_view_projection = state.camera.view_projection;
  context->ClearState();
  context->ClearDepthStencilView(depth_target.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(no_cull.Get());
  context->OMSetRenderTargets(0, nullptr, depth_target.Get());
  context->OMSetDepthStencilState(depth_write.Get(), 0);
  context->OMSetBlendState(no_colour.Get(), nullptr, 0xFFFFFFFFu);
  context->PSSetShader(game_pixel.Get(), nullptr, 0);
  context->VSSetConstantBuffers(5, 1, camera_buffer.GetAddressOf());
}
static void EndFrame() {
  // RunUpscaler's place: the compute stage's bindings are put back there.
  unit::KeepSoldiers(context.Get(), dlaa::internal::state.frame);
}

// A game's draw as command_action runs it: the shader mod's on_draw, our callback, the draw, on_drawn, our finalize.
static double render_thread_ms = 0;
// The bound pixel shader as the shader mod's state tracking names it (utils/state.hpp).
static renodx::utils::pipeline::PipelineInfo pixel_info;
static renodx::utils::state::internal::CommandListState<reshade::api::device_api::d3d11> list_state;
static void NamePixelShader(uint32_t hash) {
  constexpr auto STAGE = reshade::api::pipeline_stage::pixel_shader;
  pixel_info.shader_details.assign(1, {.shader_hash = hash, .stage = STAGE});
  list_state.snapshot.bound_pipeline_infos[renodx::utils::pipeline::GetShaderStageIndex(STAGE)] = &pixel_info;
}
template <typename Arguments>
static void Command(uint32_t shader, const Arguments& arguments, const std::function<void()>& draw) {
  const bool own_camera = std::ranges::find(dlaa::UNJITTERED_VERTEX_SHADERS, shader) != dlaa::UNJITTERED_VERTEX_SHADERS.end();
  if (own_camera) dlaa::JitterViewport(&list);
  action::CommandContext<Arguments> command = {.cmd_list = &list, .arguments = arguments, .matched_shader_hash = shader};
  command.bound_state_cache = &list_state.handle;
  const auto moved = dlaa::internal::game_viewport;
  if (Fault("corner_asked")) dlaa::internal::game_viewport.reset();
  const auto start = std::chrono::steady_clock::now();
  const auto result = dlaa::internal::OnMovingDraw(command);
  dlaa::internal::game_viewport = moved;
  // A draw left to the game's own pixel shader, which writes a colour where the game's prepass binds no target: the debug layer says
  // so at each. It stays watched for in ours.
  const bool own_pixel_shader = result.finalize_callback == nullptr && messages;
  if (own_pixel_shader) {
    D3D11_MESSAGE_ID no_target = D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET;
    D3D11_INFO_QUEUE_FILTER filter = {.DenyList = {.NumIDs = 1, .pIDList = &no_target}};
    REQUIRE(SUCCEEDED(messages->PushStorageFilter(&filter)));
  }
  draw();
  if (own_pixel_shader) {
    messages->PopStorageFilter();
  }
  if (own_camera) dlaa::RestoreViewport(&list);
  if (result.finalize_callback != nullptr) {
    const auto kept = dlaa::internal::state.camera.jitter;
    if (Fault("viewport_left_out") && own_camera) dlaa::internal::state.camera.jitter = {};
    result.finalize_callback(command, result.post_data);
    dlaa::internal::state.camera.jitter = kept;
  }
  render_thread_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// ---- the reference -------------------------------------------------------------------------------------------------------
struct GameShader {
  std::vector<uint8_t> code;
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11GeometryShader> stream;  // its SV_Position streamed out
  ComPtr<ID3D11InputLayout> layout;
};
static std::map<uint32_t, GameShader> game_shaders;
static GameShader& Game(uint32_t hash, const std::vector<D3D11_INPUT_ELEMENT_DESC>& elements) {
  auto& made = game_shaders[hash];
  if (made.shader) return made;
  made.code = GameCode(hash, "vs");
  REQUIRE(SUCCEEDED(device->CreateVertexShader(made.code.data(), made.code.size(), nullptr, made.shader.GetAddressOf())));
  const D3D11_SO_DECLARATION_ENTRY entry = {.Stream = 0, .SemanticName = "SV_Position", .SemanticIndex = 0, .StartComponent = 0, .ComponentCount = 4, .OutputSlot = 0};
  const UINT stride = 16;
  REQUIRE(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(made.code.data(), made.code.size(), &entry, 1, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, made.stream.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), made.code.data(), made.code.size(), made.layout.GetAddressOf())));
  return made;
}

// The clip positions of a draw with what is bound (every index in its order).
static std::vector<std::array<float, 4>> StreamOut(const GameShader& game, size_t vertices, const std::function<void()>& draw) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(vertices * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf())));
  const UINT offset = 0;
  ID3D11Buffer* target = buffer.Get();
  ComPtr<ID3D11PixelShader> pixel;
  context->PSGetShader(pixel.GetAddressOf(), nullptr, nullptr);
  context->PSSetShader(nullptr, nullptr, 0);
  context->GSSetShader(game.stream.Get(), nullptr, 0);
  context->SOSetTargets(1, &target, &offset);
  draw();
  target = nullptr;
  context->SOSetTargets(1, &target, &offset);
  context->GSSetShader(nullptr, nullptr, 0);
  context->PSSetShader(pixel.Get(), nullptr, 0);
  return ReadBuffer<std::array<float, 4>>(buffer.Get(), vertices);
}

// A drawn triangle by its corners' clip positions now (with the jitter, but a banner's: its viewport has it) and before (without).
struct Triangle {
  std::array<std::array<float, 4>, 3> now;
  std::array<std::array<float, 4>, 3> before;
  uint8_t kind = 0;
};
static std::vector<Triangle> triangles;
static bool viewport_jitter = false;
static void KeepTriangles(const std::vector<std::array<float, 4>>& now, const std::vector<std::array<float, 4>>& before, const std::function<uint8_t(size_t)>& kind, bool jittered_viewport) {
  viewport_jitter = jittered_viewport;
  for (size_t first = 0; first + 2 < now.size(); first += 3) {
    triangles.push_back({.now = {now[first], now[first + 1], now[first + 2]}, .before = {before[first], before[first + 1], before[first + 2]}, .kind = kind(first / 3)});
  }
}

// The triangles that have exactly the depth buffer's depth in a pixel, and where in them the pixel lies (each corner's share), by the
// card. The processor can't say it: the card puts a corner on 1/256 of a pixel in floats of its own [D3D11.3 functional spec 3.4.1],
// and in a triangle seen from its edge that much changes the motion by more than the bar.
struct CardPlace {
  uint32_t pixel = 0;  // x, y << 16
  uint32_t number = 0;
  std::array<float, 3> share = {};
};
static std::vector<CardPlace> CardPlaces() {
  static ComPtr<ID3D11VertexShader> corner_shader;
  static ComPtr<ID3D11PixelShader> place_shader;
  static ComPtr<ID3D11DepthStencilState> depth_equal;
  static ComPtr<ID3DDeviceContextState> own_state;
  if (!own_state) {
    const std::string text = R"(
struct Corner {
  float4 position : SV_Position;
  float3 share : TEXCOORD0;
};
struct Place {
  uint pixel;
  uint number;
  float3 share;
};
StructuredBuffer<float4> t_corners : register(t0);
AppendStructuredBuffer<Place> u_places : register(u0);
Corner corner_main(uint id : SV_VertexID) {
  Corner corner;
  corner.position = t_corners[id];
  corner.share = float3(id % 3u == 0u, id % 3u == 1u, id % 3u == 2u);
  return corner;
}
[earlydepthstencil] void place_main(Corner corner, uint number : SV_PrimitiveID) {
  Place place;
  place.pixel = uint(corner.position.x) | (uint(corner.position.y) << 16u);
  place.number = number;
  place.share = corner.share;
  u_places.Append(place);
})";
    const auto compile = [&](const char* entry, const char* target) {
      ComPtr<ID3DBlob> code;
      REQUIRE(SUCCEEDED(D3DCompile(text.data(), text.size(), nullptr, nullptr, nullptr, entry, target, 0, 0, code.GetAddressOf(), nullptr)));
      return code;
    };
    const auto corner_code = compile("corner_main", "vs_5_0");
    const auto place_code = compile("place_main", "ps_5_0");
    REQUIRE(SUCCEEDED(device->CreateVertexShader(corner_code->GetBufferPointer(), corner_code->GetBufferSize(), nullptr, corner_shader.GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreatePixelShader(place_code->GetBufferPointer(), place_code->GetBufferSize(), nullptr, place_shader.GetAddressOf())));
    const D3D11_DEPTH_STENCIL_DESC equal = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
    REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&equal, depth_equal.GetAddressOf())));
    ComPtr<ID3D11Device1> device1;
    REQUIRE(SUCCEEDED(device.As(&device1)));
    const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
    REQUIRE(SUCCEEDED(device1->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, own_state.GetAddressOf())));
  }
  std::vector<std::array<float, 4>> corners;
  corners.reserve(triangles.size() * 3);
  for (const auto& triangle : triangles) corners.insert(corners.end(), triangle.now.begin(), triangle.now.end());
  const auto corner_table = MakeStructured(corners);
  const UINT capacity = width * height;
  const auto places = MakeBuffer(nullptr, size_t{capacity} * sizeof(CardPlace), D3D11_BIND_UNORDERED_ACCESS, sizeof(CardPlace));
  const D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = capacity, .Flags = D3D11_BUFFER_UAV_FLAG_APPEND}};
  ComPtr<ID3D11UnorderedAccessView> places_view;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(places.Get(), &desc, places_view.GetAddressOf())));
  const auto count = MakeBuffer(nullptr, 16, D3D11_BIND_VERTEX_BUFFER);

  ComPtr<ID3DDeviceContextState> frame_state;
  context1->SwapDeviceContextState(own_state.Get(), frame_state.GetAddressOf());
  const UINT none = 0;
  context->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, depth_target.Get(), 0, 1, places_view.GetAddressOf(), &none);
  context->OMSetDepthStencilState(depth_equal.Get(), 0);
  context->RSSetState(no_cull.Get());
  const D3D11_VIEWPORT viewport = {.TopLeftX = (viewport_jitter ? jitter[0] : 0.f), .TopLeftY = (viewport_jitter ? -jitter[1] : 0.f), .Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShaderResources(0, 1, corner_table.view.GetAddressOf());
  context->VSSetShader(corner_shader.Get(), nullptr, 0);
  context->PSSetShader(place_shader.Get(), nullptr, 0);
  context->Draw(static_cast<UINT>(corners.size()), 0);
  context->ClearState();
  context->CopyStructureCount(count.Get(), 0, places_view.Get());
  context1->SwapDeviceContextState(frame_state.Get(), nullptr);
  const uint32_t found = ReadBuffer<uint32_t>(count.Get(), 1).at(0);
  REQUIRE(found != 0 && found <= capacity);
  return ReadBuffer<CardPlace>(places.Get(), found);
}

// What the reference says of a pixel: the motion of the triangle there, of several at the same depth of the one our texel fits best.
struct ReferencePixel {
  size_t triangles = 0;
  double error = 1e9;  // of our texel, in bars
  std::array<double, 2> motion = {};
  CardPlace place;
};

// T1 and T2: the motion target against the depth and the reference. Returned: the pixels compared of each kind.
static std::array<size_t, 8> Compare(const std::string& name, double fixed, double relative, bool motion = true) {
  const auto depth = ReadTexture<float>(depth_texture.Get());
  auto* target = unit::Target(dlaa::internal::state.frame);
  std::vector<std::array<uint32_t, 2>> texels(depth.size());
  if (target != nullptr) texels = ReadTexture<std::array<uint32_t, 2>>(unit::internal::state.target.Get());
  size_t drawn = 0;
  size_t missing = 0;
  size_t foreign = 0;
  for (size_t index = 0; index < depth.size(); ++index) {
    if (depth[index] == 1.f) {
      foreign += texels[index][1] != 0 ? 1 : 0;
    } else {
      ++drawn;
      missing += texels[index][1] != std::bit_cast<uint32_t>(depth[index]) ? 1 : 0;
    }
  }
  Check(drawn > 5000 && missing == 0 && foreign == 0, std::format("{} T1: {} pixels drawn, {} without our texel, {} foreign", name, drawn, missing, foreign));
  std::array<size_t, 8> kinds = {};
  if (!motion) return kinds;

  std::vector<ReferencePixel> reference(depth.size());
  double off = 0;
  for (const auto& place : CardPlaces()) {
    const uint32_t x = place.pixel & 0xFFFFu;
    const uint32_t y = place.pixel >> 16;
    const auto& triangle = triangles.at(place.number);
    // The place's pixel, and its w.
    const auto on_screen = [&](const std::array<std::array<float, 4>, 3>& corners) {
      std::array<double, 4> clip = {};
      for (size_t corner = 0; corner < 3; ++corner) {
        for (size_t axis = 0; axis < 4; ++axis) clip[axis] += static_cast<double>(place.share[corner]) * corners[corner][axis];
      }
      return std::array<double, 3>{((clip[0] / clip[3] * .5) + .5) * width, (.5 - (clip[1] / clip[3] * .5)) * height, clip[3]};
    };
    // The pixel's middle in the picture without the jitter.
    const std::array<double, 2> middle = {x + .5 - jitter[0], y + .5 + jitter[1]};
    const auto now = on_screen(triangle.now);
    const auto before = on_screen(triangle.before);
    const std::array<double, 2> drawn_at = {now[0] - (viewport_jitter ? 0. : jitter[0]), now[1] + (viewport_jitter ? 0. : jitter[1])};
    off = std::max({off, std::abs(drawn_at[0] - middle[0]), std::abs(drawn_at[1] - middle[1])});
    std::array<double, 2> moved = {};
    if (before[2] > 0) moved = {before[0] - middle[0], before[1] - middle[1]};
    auto& pixel = reference[(size_t{y} * width) + x];
    const auto& texel = texels[(size_t{y} * width) + x];
    const double error = std::hypot(Half(texel[0] & 0xFFFFu) - moved[0], Half(texel[0] >> 16) - moved[1]) / (fixed + (std::hypot(moved[0], moved[1]) * relative));
    ++pixel.triangles;
    if (error < pixel.error) {
      pixel.error = error;
      pixel.motion = moved;
      pixel.place = place;
    }
  }
  Check(off <= 1. / 256., std::format("{} T2's reference: the card's places lie at most {:.5f} px from their pixels' middles", name, off));

  size_t compared = 0;
  size_t unknown = 0;
  size_t unclear = 0;
  size_t wrong = 0;
  double worst = 0;
  std::array<size_t, 8> wrong_kinds = {};
  for (size_t index = 0; index < depth.size(); ++index) {
    if (depth[index] == 1.f || texels[index][1] != std::bit_cast<uint32_t>(depth[index])) continue;
    const auto& expected = reference[index];
    if (expected.triangles == 0) {
      ++unknown;
      continue;
    }
    const uint8_t kind = triangles[expected.place.number].kind;
    // Several at one depth: ours must be one of them.
    if (expected.triangles == 1) {
      ++compared;
      ++kinds[kind];
    } else {
      ++unclear;
    }
    worst = std::max(worst, expected.error);
    if (expected.error > 1) {
      ++wrong_kinds[kind];
      if (++wrong <= 8) {
        std::printf("     pixel %zu, %zu: triangle %u of kind %u at %.6f %.6f %.6f, its motion %.4f %.4f px, ours %.4f %.4f\n", index % width, index / width, expected.place.number, kind, expected.place.share[0],
                    expected.place.share[1], expected.place.share[2], expected.motion[0], expected.motion[1], Half(texels[index][0] & 0xFFFFu), Half(texels[index][0] >> 16));
      }
    }
  }
  // Every pixel comes from one of the streamed-out triangles: one whose depth is off in a bit is left out above, so only few may be.
  Check(wrong == 0 && compared * 10 >= drawn * 9 && unknown * 1000 <= drawn, std::format("{} T2: {} compared ({} without a triangle at that depth, {} with several), {} past the bar (by kind {} {} {} {}), worst {:.3f} of it", name, compared, unknown, unclear, wrong, wrong_kinds[0], wrong_kinds[1],
                                                              wrong_kinds[2], wrong_kinds[3], worst));
  return kinds;
}
static void ExpectZero(const std::string& name) {
  const auto texels = ReadTexture<std::array<uint32_t, 2>>(unit::internal::state.target.Get());
  size_t written = 0;
  size_t moving = 0;
  for (const auto& texel : texels) {
    if (texel[1] == 0) continue;
    ++written;
    moving += (texel[0] & 0x7FFF7FFFu) != 0 ? 1 : 0;
  }
  Check(unit::Target(dlaa::internal::state.frame) != nullptr && written > 5000 && moving == 0, std::format("{} T4: {} pixels, {} not exactly 0", name, written, moving));
}

// ---- soldiers ------------------------------------------------------------------------------------------------------------
struct SoldierVertex {
  std::array<float, 4> position = {};
  float weight = 0;
  std::array<uint8_t, 4> bones = {};
  std::array<float, 2> normal = {};
  std::array<float, 2> texcoord = {};
};
struct Matrix {
  std::array<float, 16> rows = {};
};
struct Bone {
  std::array<float, 4> turn = {1, 0, 0, 0};
  std::array<float, 4> place = {};
};
struct Record {
  std::array<uint32_t, 12> words = {};
};
struct Pose {
  Matrix matrix;
  std::array<Bone, 3> bones;
};
struct Mesh {
  const unit::Shader* shader = nullptr;
  int bones = 0;
  UINT first_index = 0;
  UINT indices = 0;
  INT base_vertex = 0;
  size_t pixel_shader = 0;  // of unit::SOLDIER_PIXEL_SHADERS
};
struct Body {
  std::array<uint32_t, 4> numbers = {};
  size_t mesh = 0;
  uint32_t part = 0;
  uint32_t shown = 0xFFFF;  // of its pixels: all; less: it fades
  Pose pose;
  uint8_t kind = 0;      // this frame's: 0 whole, 1 the matrix alone, 2 new, 3 a twin
  const Body* last = nullptr;
};
static std::mt19937 random_engine(20261224);
static float Random(float low, float high) { return std::uniform_real_distribution<float>(low, high)(random_engine); }

struct Army {
  std::vector<Mesh> meshes;
  ComPtr<ID3D11Buffer> vertices;
  ComPtr<ID3D11Buffer> indices;
};
static Army army;
static GameShader& SoldierShader(const Mesh& mesh) {
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements = {{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}};
  if (mesh.bones == 2) elements.push_back({"BLENDWEIGHT", 0, DXGI_FORMAT_R32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0});
  if (mesh.bones != 0) elements.push_back({"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0});
  elements.push_back({"NORMAL", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0});
  elements.push_back({"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0});
  return Game(mesh.shader->hash, elements);
}
// Two meshes a shader, of loose triangles in a man's box; a part of them belong to one head or shield alone.
static void MakeArmy(UINT triangles) {
  constexpr std::array<int, 12> BONES = {0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2};
  constexpr std::array<size_t, 12> PIXEL_SHADERS = {0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 1, 1};  // with and without a choice of heads
  army = {};
  std::vector<SoldierVertex> vertices;
  std::vector<uint16_t> indices;
  for (size_t index = 0; index < 24; ++index) {
    Mesh mesh = {.shader = &unit::SHADERS[index % 12], .bones = BONES[index % 12], .first_index = static_cast<UINT>(indices.size()), .indices = triangles * 3, .base_vertex = static_cast<INT>(vertices.size()), .pixel_shader = PIXEL_SHADERS[index % 12]};
    for (UINT triangle = 0; triangle < triangles; ++triangle) {
      const std::array<float, 3> middle = {Random(-.4f, .4f), Random(0.f, 1.8f), Random(-.3f, .3f)};
      // Heads and shields of a choice (4 to 6), a part without a cut-out (2), the rest with the mesh's own.
      const float kind = (triangle % 4 == 0) ? static_cast<float>(4 + (triangle / 4 % 3)) : ((triangle % 8 == 1) ? 2.f : 0.f);
      const float variant = static_cast<float>(triangle / 12 % 3);
      const uint8_t first = static_cast<uint8_t>(random_engine() % 3);
      const uint8_t second = static_cast<uint8_t>(random_engine() % 3);
      for (int corner = 0; corner < 3; ++corner) {
        vertices.push_back({.position = {middle[0] + Random(-.25f, .25f), middle[1] + Random(-.25f, .25f), middle[2] + Random(-.25f, .25f), 1.f},
                            .weight = (corner == 0 ? 1.f : Random(0.f, 1.f)),
                            .bones = {0, second, first, 0},
                            .texcoord = {variant + Random(0.f, .9f), 1.f - (kind + Random(0.f, .9f))}});
        indices.push_back(static_cast<uint16_t>((triangle * 3) + corner));
      }
    }
    army.meshes.push_back(mesh);
  }
  army.vertices = MakeBuffer(vertices.data(), vertices.size() * sizeof(SoldierVertex), D3D11_BIND_VERTEX_BUFFER);
  army.indices = MakeBuffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
}
static Pose MakePose(float x, float z, float angle) {
  Pose pose;
  pose.matrix.rows = {std::cos(angle), 0, std::sin(angle), x, 0, 1, 0, 2.f, -std::sin(angle), 0, std::cos(angle), z, 0, 0, 0, 1};
  for (auto& bone : pose.bones) {
    const float half = Random(-.4f, .4f);
    const float axis = Random(0.f, 6.28f);
    bone.turn = {std::cos(half), std::sin(half) * std::cos(axis), std::sin(half) * std::sin(axis) * .6f, std::sin(half) * std::sin(axis) * .8f};
    bone.place = {Random(-.1f, .1f), Random(-.1f, .1f), Random(-.1f, .1f), 0};
  }
  return pose;
}
static Body MakeBody(size_t mesh) {
  // 20 to 200 m in front of a camera at (900, 14, 700) that looks along z.
  const float away = Random(20.f, 200.f);
  Body body = {.mesh = mesh, .part = static_cast<uint32_t>(random_engine() % 3) | (static_cast<uint32_t>(random_engine() % 3) << 5)};
  body.numbers = {std::bit_cast<uint32_t>(Random(.75f, 1.25f)), std::bit_cast<uint32_t>(Random(.875f, 1.125f)), std::bit_cast<uint32_t>(Random(0.f, 1.f)), std::bit_cast<uint32_t>(Random(0.f, 1.f))};
  body.pose = MakePose(900.f + (Random(-.4f, .4f) * away), 700.f + away, Random(0.f, 6.28f));
  if (random_engine() % 10 == 0) body.shown = static_cast<uint32_t>(random_engine() & 0xFFFFu);
  return body;
}

// The game's tables for `bodies` in their order, from the poses `pose` gives; `spare` old rows behind the count.
struct Tables {
  Structured entries, matrices, bones, records;
};
static Tables MakeTables(const std::vector<const Body*>& bodies, const std::function<Pose(const Body&)>& pose, UINT spare, size_t least = 0) {
  std::vector<std::array<uint32_t, 2>> entries;
  std::vector<Matrix> matrices;
  std::vector<Bone> bones;
  std::vector<Record> records;
  const size_t rows = std::max(bodies.size() + spare, least);
  // Rows are the visible list's order, not the draws': row = the place counted from the end.
  matrices.resize(rows);
  records.resize(rows);
  bones.resize(rows * 3);
  for (size_t index = 0; index < bodies.size(); ++index) {
    const size_t row = index;
    const Pose posed = pose(*bodies[index]);
    matrices[row] = posed.matrix;
    std::ranges::copy(posed.bones, bones.begin() + static_cast<ptrdiff_t>(row * 3));
    auto& words = records[row].words;
    words[0] = bodies[index]->shown;
    words[1] = bodies[index]->part;
    words[2] = bodies[index]->numbers[0];
    words[3] = bodies[index]->numbers[1];
    words[10] = bodies[index]->numbers[2];
    words[11] = bodies[index]->numbers[3];
    entries.push_back({static_cast<uint32_t>(row), static_cast<uint32_t>(row * 3)});
  }
  // Old rows: soldiers of the frames before, somewhere else.
  for (size_t row = bodies.size(); row < rows && !bodies.empty(); ++row) {
    records[row] = records[row % bodies.size()];
    matrices[row] = matrices[row % bodies.size()];
    matrices[row].rows[3] += 9.f;
    entries.push_back({static_cast<uint32_t>(row), static_cast<uint32_t>(row * 3)});
  }
  return {MakeStructured(entries, 8), MakeStructured(matrices, 64), MakeStructured(bones, 32), MakeStructured(records, 48)};
}
static void BindTables(const Tables& tables) {
  const std::array<ID3D11ShaderResourceView*, 4> views = {tables.entries.view.Get(), tables.matrices.view.Get(), tables.bones.view.Get(), tables.records.view.Get()};
  context->VSSetShaderResources(8, 4, views.data());
  context->PSSetShaderResources(11, 1, tables.records.view.GetAddressOf());
}

// The game's two pixel shaders with the pictures they cut out by.
static void BindPixelShader(const Mesh& mesh) {
  static std::array<ComPtr<ID3D11PixelShader>, unit::SOLDIER_PIXEL_SHADERS.size()> shaders;
  static std::array<ComPtr<ID3D11ShaderResourceView>, 3> pictures;  // t0, t6, t7
  static ComPtr<ID3D11SamplerState> sampler;
  if (!sampler) {
    for (size_t index = 0; index < shaders.size(); ++index) {
      const auto code = GameCode(unit::SOLDIER_PIXEL_SHADERS[index].hash, "ps");
      REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shaders[index].GetAddressOf())));
    }
    for (size_t index = 0; index < pictures.size(); ++index) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = (index == 2 ? 1u : 0u), .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                         .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS};
      std::vector<uint32_t> texels(size_t{64} * 64);
      for (size_t texel = 0; texel < texels.size(); ++texel) {
        // Holes in alpha, wider ones in the shields' picture; the noise in red.
        const double wave = std::sin(static_cast<double>(texel % 64) * (index == 0 ? .8 : .4)) * std::cos(static_cast<double>(texel / 64) * .7);
        texels[texel] = (index == 2) ? static_cast<uint32_t>(random_engine() & 0xFFu) : (static_cast<uint32_t>(160. + (90. * wave)) << 24);
      }
      ComPtr<ID3D11Texture2D> texture;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())));
      context->UpdateSubresource(texture.Get(), 0, nullptr, texels.data(), 64 * 4, 0);
      REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, pictures[index].GetAddressOf())));
      if (index != 2) context->GenerateMips(pictures[index].Get());
    }
    const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_ANISOTROPIC, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 8, .MaxLOD = 32.f};
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, sampler.GetAddressOf())));
  }
  context->PSSetShader(shaders[mesh.pixel_shader].Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, pictures[0].GetAddressOf());
  context->PSSetShaderResources(6, 1, pictures[1].GetAddressOf());
  context->PSSetShaderResources(7, 1, pictures[2].GetAddressOf());
  context->PSSetSamplers(4, 1, sampler.GetAddressOf());
  NamePixelShader(unit::SOLDIER_PIXEL_SHADERS[mesh.pixel_shader].hash);
}

// A draw's b0 as an engine uploads it: one small buffer, written before each draw; ReShade's two events around it.
struct UnitRow {
  float w = 1.f;
  uint32_t row = 0;
  uint32_t bone = 0;
  uint32_t bones = 3;
};
static bool uploads_seen = true;  // false: as if another context had written them, so every row is copied on the card
static ID3D11Buffer* UploadUnitRow(const UnitRow& row) {
  static const ComPtr<ID3D11Buffer> buffer = MakeBuffer(nullptr, sizeof(UnitRow), D3D11_BIND_CONSTANT_BUFFER, 0, D3D11_USAGE_DYNAMIC);
  const reshade::api::resource resource = {reinterpret_cast<uint64_t>(buffer.Get())};
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
  auto start = std::chrono::steady_clock::now();
  if (uploads_seen) uploads::internal::OnMapBufferRegion(nullptr, resource, 0, UINT64_MAX, reshade::api::map_access::write_discard, &mapped.pData);
  auto spent = std::chrono::steady_clock::now() - start;
  std::memcpy(mapped.pData, &row, sizeof(row));
  start = std::chrono::steady_clock::now();
  if (uploads_seen) uploads::internal::OnUnmapBufferRegion(nullptr, resource);
  spent += std::chrono::steady_clock::now() - start;
  render_thread_ms += std::chrono::duration<double, std::milli>(spent).count();
  context->Unmap(buffer.Get(), 0);
  return buffer.Get();
}
static void SeeUploads(bool seen) {
  uploads_seen = seen;
  uploads::internal::buffers.clear();
}

static std::vector<Tables> kept_tables;  // the game's own buffers live on: their addresses don't come back
// One frame of soldiers, sorted by mesh into draws of at most `largest`; `compare`: the reference too.
static void DrawArmy(const std::vector<Body>& bodies, bool compare, UINT largest = 1000, size_t least_rows = 0, bool second_upload = false) {
  std::vector<const Body*> order;
  std::vector<std::array<size_t, 3>> draws;  // mesh, first, count
  for (size_t mesh = 0; mesh < army.meshes.size(); ++mesh) {
    size_t count = 0;
    for (const auto& body : bodies) {
      if (body.mesh != mesh) continue;
      if (count % largest == 0) draws.push_back({mesh, order.size(), 0});
      order.push_back(&body);
      ++draws.back()[2];
      ++count;
    }
  }
  const auto own = [](const Body& body) { return body.pose; };
  const auto last = [](const Body& body) {
    Pose pose = body.pose;
    if (body.kind == 0 && body.last != nullptr) pose = body.last->pose;
    if (body.kind == 1) pose.matrix = body.last->pose.matrix;
    return pose;
  };
  kept_tables.push_back(MakeTables(order, own, 60, least_rows));
  Tables tables = kept_tables.back();
  Tables last_tables = compare ? MakeTables(order, last, 60) : Tables{};
  const auto last_rows = ViewProjection(last_view);
  std::array<float, 48> last_upload = {};
  std::copy(last_rows.begin(), last_rows.end(), last_upload.begin() + 32);
  const auto last_camera = MakeBuffer(last_upload.data(), sizeof(last_upload), D3D11_BIND_CONSTANT_BUFFER);
  const UINT stride = sizeof(SoldierVertex);
  const UINT offset = 0;
  BindTables(tables);
  // The last rows drawn first: a draw's place in the frame isn't its rows' place in the tables.
  if (!second_upload) std::ranges::reverse(draws);
  size_t number = 0;
  for (const auto& [mesh_index, first, count] : draws) {
    const Mesh& mesh = army.meshes[mesh_index];
    auto& game = SoldierShader(mesh);
    if (second_upload && number++ == draws.size() / 2) {
      // The game writes its tables anew in the middle: the draws from here on have their soldiers in the first rows.
      std::vector<const Body*> rest(order.begin() + static_cast<ptrdiff_t>(first), order.end());
      const Tables next = MakeTables(rest, own, 60 + static_cast<UINT>(first), least_rows);
      const auto copy = [&](const Structured& to, const Structured& from) {
        context->CopyResource(to.buffer.Get(), from.buffer.Get());
        if (!Fault("upload_missed")) unit::internal::OnCopyResource(nullptr, {}, {reinterpret_cast<uint64_t>(to.buffer.Get())});
      };
      copy(tables.entries, next.entries);
      copy(tables.matrices, next.matrices);
      copy(tables.bones, next.bones);
      copy(tables.records, next.records);
      for (auto& draw : draws) {
        if (draw[1] >= first) draw[2] |= size_t{1} << 40;
      }
    }
    const bool moved = (count >> 40) != 0;
    const size_t base = moved ? first - draws[draws.size() / 2][1] : first;
    const UINT instances = static_cast<UINT>(count & 0xFFFFFFFFu);
    ID3D11Buffer* constants = UploadUnitRow({.row = static_cast<uint32_t>(base), .bone = static_cast<uint32_t>(base * 3)});
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetInputLayout(game.layout.Get());
    context->IASetVertexBuffers(0, 1, army.vertices.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(army.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->VSSetShader(game.shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, &constants);
    BindPixelShader(mesh);
    const auto draw = [&] { context->DrawIndexedInstanced(mesh.indices, instances, mesh.first_index, mesh.base_vertex, 0); };
    Command(mesh.shader->hash, action::DrawIndexedArguments{.index_count = mesh.indices, .instance_count = instances, .first_index = mesh.first_index, .vertex_offset = mesh.base_vertex}, draw);
    if (compare) {
      const auto now = StreamOut(game, size_t{mesh.indices} * instances, draw);
      const UnitRow last_row = {.row = static_cast<uint32_t>(first), .bone = static_cast<uint32_t>(first * 3)};
      const auto last_constants = MakeBuffer(&last_row, 16, D3D11_BIND_CONSTANT_BUFFER);
      BindTables(last_tables);
      context->VSSetConstantBuffers(0, 1, last_constants.GetAddressOf());
      context->VSSetConstantBuffers(5, 1, last_camera.GetAddressOf());
      const auto before = StreamOut(game, size_t{mesh.indices} * instances, draw);
      BindTables(tables);
      context->VSSetConstantBuffers(5, 1, camera_buffer.GetAddressOf());
      KeepTriangles(now, before, [&](size_t triangle) { return order[first + (triangle * 3 / mesh.indices)]->kind; }, false);
    }
  }
}

// T1b: the depth without ours, drawn again into the same buffer, is the one with ours in every bit.
static void CompareDepth(const std::string& name, const std::vector<Body>& bodies) {
  const auto with = ReadTexture<uint32_t>(depth_texture.Get());
  context->ClearDepthStencilView(depth_target.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
  dlaa::sliders.object_motion = 0.f;
  DrawArmy(bodies, false);
  dlaa::sliders.object_motion = 1.f;
  const auto without = ReadTexture<uint32_t>(depth_texture.Get());
  size_t drawn = 0;
  size_t other = 0;
  for (size_t index = 0; index < with.size(); ++index) {
    drawn += without[index] != std::bit_cast<uint32_t>(1.f) ? 1 : 0;
    other += without[index] != with[index] ? 1 : 0;
  }
  Check(drawn > 5000 && other == 0, std::format("{} T1b: {} pixels drawn without ours, {} with another depth", name, drawn, other));
}
static size_t KnownRows() {
  return static_cast<size_t>(std::ranges::count(unit::internal::state.drawn, 1u, &unit::internal::DrawnUnit::known));
}

// aa_dlaa_prepare over the frame: the motion the upscaler gets, with and without ours.
static std::vector<std::array<float, 2>> Prepare(ID3D11ShaderResourceView* object_motion, bool with_fault) {
  static ComPtr<ID3D11ComputeShader> shader;
  static ComPtr<ID3D11ComputeShader> faulty;
  if (!shader) {
    REQUIRE(SUCCEEDED(device->CreateComputeShader(std::data(__aa_dlaa_prepare), std::size(__aa_dlaa_prepare), nullptr, shader.GetAddressOf())));
    const auto code = Compile("aa_dlaa_prepare.cs_5_0.hlsl", "cs_5_0");
    REQUIRE(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, faulty.GetAddressOf())));
  }
  const auto make = [&](DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11UnorderedAccessView>* view) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE};
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(texture->Get(), nullptr, view->GetAddressOf())));
  };
  std::array<ComPtr<ID3D11Texture2D>, 3> textures;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 3> views;
  make(DXGI_FORMAT_R16G16B16A16_FLOAT, &textures[0], &views[0]);
  make(DXGI_FORMAT_R32_FLOAT, &textures[1], &views[1]);
  make(DXGI_FORMAT_R32G32_FLOAT, &textures[2], &views[2]);
  const auto& state = dlaa::internal::state;
  const auto settings = dlaa::internal::MakeShaderSettings(width, height, {});
  const auto taa = dlaa::internal::MakeTaaConstants(state.camera, state.previous_view_projection, true);
  // aa.hlsli's aa_taa has one row more, the census's: 0.
  std::array<uint8_t, sizeof(taa) + 16> taa_rows = {};
  std::memcpy(taa_rows.data(), &taa, sizeof(taa));
  const std::array<ComPtr<ID3D11Buffer>, 2> buffers = {MakeBuffer(&settings, sizeof(settings), D3D11_BIND_CONSTANT_BUFFER), MakeBuffer(taa_rows.data(), sizeof(taa_rows), D3D11_BIND_CONSTANT_BUFFER)};
  const std::array<ID3D11Buffer*, 2> bound = {buffers[0].Get(), buffers[1].Get()};
  const std::array<ID3D11ShaderResourceView*, 3> inputs = {depth_view.Get(), depth_view.Get(), object_motion};
  const std::array<ID3D11UnorderedAccessView*, 3> uavs = {views[0].Get(), views[1].Get(), views[2].Get()};
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->CSSetShader((with_fault ? faulty : shader).Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 2, bound.data());
  context->CSSetShaderResources(0, 3, inputs.data());
  context->CSSetUnorderedAccessViews(0, 3, uavs.data(), nullptr);
  context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  context->ClearState();
  return ReadTexture<std::array<float, 2>>(textures[2].Get());
}

static View Camera(double x, double yaw) { return MakeView(900 + x, 14, 700, yaw, .07); }

static void TestSoldiers() {
  MakeArmy(40);
  std::vector<Body> first;
  for (size_t index = 0; index < 2400; ++index) first.push_back(MakeBody(index % 24));
  // 20 pairs with the same numbers in the same mesh: nobody can tell them apart.
  for (size_t pair = 0; pair < 20; ++pair) {
    const size_t at = 2000 + (pair * 2);
    first[at + 1].mesh = first[at].mesh;
    first[at + 1].numbers = first[at].numbers;
  }
  BeginFrame(Camera(0, 0), {.23f, -.31f});
  DrawArmy(first, false);
  EndFrame();

  // Frame 2.
  std::vector<Body> second;
  size_t others = 0;
  size_t fades = 0;
  for (size_t index = 0; index < first.size(); ++index) {
    const bool twin = index >= 2000 && index < 2040;
    if (!twin && index % 10 < 3) continue;  // gone
    Body body = first[index];
    body.last = &first[index];
    body.pose = MakePose(body.pose.matrix.rows[3] + Random(-.15f, .15f), body.pose.matrix.rows[11] + Random(-.15f, .15f), Random(0.f, 6.28f));
    body.kind = twin ? 3 : 0;
    if (!twin && index % 10 == 3 && others < 50) {
      ++others;
      body.mesh = (body.mesh + 12) % 24;  // another mesh of the same shader
      body.kind = 1;
    }
    if (!twin && index % 10 == 4 && fades < 40) {
      // Two detail levels fade: the soldier once more in a mesh he had not.
      ++fades;
      Body fading = body;
      fading.mesh = (body.mesh + 12) % 24;
      fading.kind = 1;
      second.push_back(fading);
    }
    second.push_back(body);
  }
  for (size_t index = 0; index < 720; ++index) {
    second.push_back(MakeBody(index % 24));
    second.back().kind = 2;
  }
  std::ranges::shuffle(second, random_engine);
  triangles.clear();
  BeginFrame(Camera(.4, .004), {-.37f, .12f});
  DrawArmy(second, true);
  const auto kinds = Compare("soldiers", .02, 1. / 1024.);
  Check(std::ranges::all_of(kinds.begin(), kinds.begin() + 4, [](size_t pixels) { return pixels > 200; }), std::format("soldiers T3: pixels whole {}, matrix alone {}, new {}, twins {}", kinds[0], kinds[1], kinds[2], kinds[3]));
  Check(KnownRows() == unit::internal::state.drawn.size(), std::format("soldiers: {} of {} draws have their row from its upload", KnownRows(), unit::internal::state.drawn.size()));
  CompareDepth("soldiers", second);
  EndFrame();

  // Everything still, the camera too (another jitter): 0. Twins have the camera's motion: 0 as well.
  std::vector<Body> third = second;
  for (size_t index = 0; index < third.size(); ++index) third[index].last = &second[index];
  BeginFrame(Camera(.4, .004), {.11f, .42f});
  DrawArmy(third, false);
  ExpectZero("soldiers");
  EndFrame();

  // The camera alone moves: the depth's own motion.
  BeginFrame(Camera(.8, .009), {.4f, -.2f});
  DrawArmy(third, false);
  EndFrame();
  auto* target = unit::Target(dlaa::internal::state.frame);
  const auto depth = ReadTexture<float>(depth_texture.Get());
  const auto with = Prepare(target, false);
  const auto camera_motion = Prepare(nullptr, false);
  size_t compared = 0;
  size_t wrong = 0;
  double worst = 0;
  for (size_t index = 0; index < depth.size(); ++index) {
    if (depth[index] == 1.f) continue;
    ++compared;
    const double error = std::hypot(with[index][0] - camera_motion[index][0], with[index][1] - camera_motion[index][1]);
    const double bar = .02 + (std::hypot(camera_motion[index][0], camera_motion[index][1]) / 512.);
    worst = std::max(worst, error / bar);
    wrong += error > bar ? 1 : 0;
  }
  Check(compared > 5000 && wrong == 0, std::format("soldiers T5: {} pixels, {} past the bar, worst {:.3f} of it", compared, wrong, worst));

  // A wall in front of the men, drawn later.
  const char* wall = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(id & 1 ? 0.5 : -0.5, id & 2 ? 1 : -1, 0.5, 1); }";
  ComPtr<ID3DBlob> code;
  REQUIRE(SUCCEEDED(D3DCompile(wall, std::strlen(wall), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr)));
  ComPtr<ID3D11VertexShader> wall_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, wall_shader.GetAddressOf())));
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(no_cull.Get());
  context->OMSetRenderTargets(0, nullptr, depth_target.Get());
  context->OMSetDepthStencilState(depth_write.Get(), 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  context->VSSetShader(wall_shader.Get(), nullptr, 0);
  context->Draw(4, 0);
  const auto behind = ReadTexture<std::array<uint32_t, 2>>(unit::internal::state.target.Get());
  const auto wall_depth = ReadTexture<float>(depth_texture.Get());
  const auto wall_with = Prepare(target, Fault("depth_not_compared"));
  const auto wall_camera = Prepare(nullptr, false);
  size_t covered = 0;
  size_t taken = 0;
  for (size_t index = 0; index < depth.size(); ++index) {
    if (wall_depth[index] != .5f || behind[index][1] == 0) continue;
    ++covered;
    taken += wall_with[index] != wall_camera[index] ? 1 : 0;
  }
  Check(covered > 1000 && taken == 0, std::format("soldiers T6: {} pixels of the wall in front of men, {} with their motion", covered, taken));
}

static void TestTables() {
  // Tables that shrink from a battle's to a campaign's and grow again; one written twice within a prepass. The draws' rows are
  // copied on the card here.
  SeeUploads(false);
  std::vector<Body> few;
  for (size_t index = 0; index < 24; ++index) few.push_back(MakeBody(index));
  for (auto& body : few) {
    const float x = 900.f + Random(-6.f, 6.f);
    body.pose = MakePose(x, 700.f + Random(20.f, 30.f), Random(0.f, 6.28f));
  }
  std::vector<std::vector<Body>> frames = {few};
  frames.reserve(8);
  int64_t step = 0;
  for (const auto& [rows, twice] : {std::pair<size_t, bool>{8317, false}, {0, false}, {0, true}, {8317, true}, {8317, false}}) {
    triangles.clear();
    BeginFrame(Camera(.1 * static_cast<double>(step), 0), {.2f, .3f});
    const auto& last = frames.back();
    std::vector<Body> next = last;
    for (size_t index = 0; index < next.size(); ++index) {
      next[index].last = (step == 0) ? nullptr : &last[index];
      next[index].kind = (step == 0) ? 2 : 0;
      next[index].pose = MakePose(last[index].pose.matrix.rows[3] + .1f, last[index].pose.matrix.rows[11], Random(0.f, 6.28f));
    }
    frames.push_back(std::move(next));
    DrawArmy(frames.back(), true, 1, rows, twice);
    if (step != 0) Compare(std::format("tables T10 step {} ({} rows{})", step, rows, (twice ? ", written twice" : "")), .02, 1. / 1024.);
    EndFrame();
    ++step;
  }
  Check(!unit::internal::state.drawn.empty() && KnownRows() == 0, std::format("T10: {} draws, {} have their row from its upload", unit::internal::state.drawn.size(), KnownRows()));
  SeeUploads(true);
  // The row off: no call of ours. The device gone: all let go.
  dlaa::sliders.object_motion = 0.f;
  BeginFrame(Camera(0, 0), {});
  DrawArmy(few, false);
  Check(unit::Target(dlaa::internal::state.frame) == nullptr && unit::internal::state.frame != dlaa::internal::state.frame, "T10: the row off, nothing of ours runs");
  dlaa::sliders.object_motion = 1.f;
  dlaa::internal::OnDestroyDevice(&mock_device);
  Check(!unit::internal::state.device, "T10: the device gone, everything let go");
}

// ---- grass ---------------------------------------------------------------------------------------------------------------
static void TestGrass(uint32_t hash, uint32_t colour_hash) {
  auto& game = Game(hash, {{"TEXCOORD", 0, DXGI_FORMAT_R32_UINT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1}, {"TEXCOORD", 1, DXGI_FORMAT_R32_UINT, 0, 4, D3D11_INPUT_PER_INSTANCE_DATA, 1}});
  // Patches of 8 m at (900, 700) + : their byte pair times 8 less 1,024 and the blade's own place.
  std::vector<uint32_t> blades(8192);
  for (auto& blade : blades) blade = random_engine();
  for (auto& blade : blades) blade &= 0x01FFFFFFu;  // two kinds
  std::vector<uint32_t> heights(1024 * 1024);
  // Eighths of the height in the low byte (.4 to 1.2 m by cb0[3].y); a 1 above it: grass grows there.
  for (auto& value : heights) value = (8u + (random_engine() % 16)) | ((random_engine() % 4 != 0) ? 0x100u : 0u);
  std::vector<std::array<uint32_t, 8>> kinds(256);
  for (auto& kind : kinds) kind = {0, 0x40004000u, 0x7FFF0000u, 0x20003000u, std::bit_cast<uint32_t>(1.6f), std::bit_cast<uint32_t>(.09f), std::bit_cast<uint32_t>(.6f), 0};
  std::vector<std::array<uint32_t, 2>> patches;
  for (uint32_t x = 0; x < 6; ++x) {
    // (1,024 + 40) / 8 = 133 on x, (1,024 + 24) / 8 = 131 on z.
    for (uint32_t z = 0; z < 3; ++z) patches.push_back({(x * 7 + z) * 64, (2048u << 16) | ((131u + z) << 8) | (130u + x)});
  }
  const auto blade_table = MakeStructured(blades, 4);
  const auto height_table = MakeStructured(heights, 4);
  const auto kind_table = MakeStructured(kinds, 32);
  const auto stream = MakeBuffer(patches.data(), patches.size() * 8, D3D11_BIND_VERTEX_BUFFER);
  std::vector<std::array<float, 4>> ground(64 * 64);
  for (size_t index = 0; index < ground.size(); ++index) ground[index] = {.05f * std::sin(static_cast<float>(index % 64)), 2.f + (.2f * std::sin(static_cast<float>(index) * .1f)), .05f, 0.f};
  const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const auto image = [&](bool heights_image) {
    auto texels = ground;
    if (heights_image) {
      for (auto& texel : texels) texel = {texel[1], 0, 0, 0};
    } else {
      for (auto& texel : texels) texel = {texel[0], texel[2], 0, 0};
    }
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = 64 * 16};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())));
    return view;
  };
  const auto normals = image(false);
  const auto levels = image(true);
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = 32.f};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
  using Wind = std::array<float, 20>;
  // The blade's place and its own sway hang on frac(sin(x) * 43758.5): one rounding more or less in x gives another blade, so the
  // streamed-out copy of the game's shader is no reference for them. `hashed` false: neither moves anything.
  const auto wind = [](float phase, bool hashed) {
    return Wind{40.f, 0.f, 0.f, 400.f, .8f, .6f, phase * .31f, phase * .17f, 3.f, 1.f, 0.f, (hashed ? .1f : 0.f), phase * .23f, .4f, (hashed ? .35f : 0.f), .5f, .4f, 1.1f, 0.f, 0.f};
  };
  // The grass lies round (40, 24): its shader takes 1,024 off the patches.
  const auto view = [](double x) { return MakeView(36 + x, 5, 4, 0, .12); };
  const auto draw_frame = [&](const Wind& now, const Wind* before) {
    const auto rows = MakeBuffer(now.data(), sizeof(now), D3D11_BIND_CONSTANT_BUFFER);
    kept_tables.push_back({.entries = {.buffer = rows}});
    const std::array<ID3D11ShaderResourceView*, 3> tables = {blade_table.view.Get(), height_table.view.Get(), kind_table.view.Get()};
    const std::array<ID3D11ShaderResourceView*, 2> images = {normals.Get(), levels.Get()};
    const UINT stride = 8;
    const UINT offset = 0;
    context->VSSetShaderResources(0, 3, tables.data());
    context->VSSetShaderResources(5, 2, images.data());
    context->VSSetSamplers(1, 1, sampler.GetAddressOf());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetInputLayout(game.layout.Get());
    context->IASetVertexBuffers(0, 1, stream.GetAddressOf(), &stride, &offset);
    context->VSSetShader(game.shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, rows.GetAddressOf());
    const UINT vertices = 2048 * 3;
    const UINT instances = static_cast<UINT>(patches.size());
    const auto draw = [&] { context->DrawInstanced(vertices, instances, 0, 0); };
    Command(hash, action::DrawArguments{.vertex_count = vertices, .instance_count = instances}, draw);
    if (before == nullptr) return;
    const auto clips = StreamOut(game, size_t{vertices} * instances, draw);
    const auto last_rows = MakeBuffer(before->data(), sizeof(*before), D3D11_BIND_CONSTANT_BUFFER);
    std::array<float, 48> last_upload = {};
    const auto last_camera_rows = ViewProjection(last_view);
    std::copy(last_camera_rows.begin(), last_camera_rows.end(), last_upload.begin() + 32);
    const auto last_camera = MakeBuffer(last_upload.data(), sizeof(last_upload), D3D11_BIND_CONSTANT_BUFFER);
    context->VSSetConstantBuffers(0, 1, last_rows.GetAddressOf());
    context->VSSetConstantBuffers(5, 1, last_camera.GetAddressOf());
    const auto last_clips = StreamOut(game, size_t{vertices} * instances, draw);
    context->VSSetConstantBuffers(5, 1, camera_buffer.GetAddressOf());
    triangles.clear();
    KeepTriangles(clips, last_clips, [](size_t) { return uint8_t{0}; }, false);
  };
  const std::string name = std::format("grass {:08X}", hash);
  // Last frame's wind over this frame's blades: only rows 1, 3 (but y) and 4 are the wind.
  for (const bool hashed : {false, true}) {
    const Wind first = wind(1.f, hashed);
    const Wind second = wind(1.6f, hashed);
    BeginFrame(view(0), {.3f, .1f});
    draw_frame(first, nullptr);
    BeginFrame(view(.05), {-.2f, .4f});
    draw_frame(second, &first);
    Compare(name + (hashed ? " T7 with its own sway" : " T7"), .02, 1. / 1024., !hashed);
    // How many of its own pixels the game's colour pass meets with EQUAL on the same depth.
    auto& colour = Game(colour_hash, {{"TEXCOORD", 0, DXGI_FORMAT_R32_UINT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1}, {"TEXCOORD", 1, DXGI_FORMAT_R32_UINT, 0, 4, D3D11_INPUT_PER_INSTANCE_DATA, 1}});
    const auto count = [&](const GameShader& shader, D3D11_COMPARISON_FUNC compare) {
      const D3D11_DEPTH_STENCIL_DESC test = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = compare};
      ComPtr<ID3D11DepthStencilState> state;
      ComPtr<ID3D11Query> query;
      const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_OCCLUSION};
      REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&test, state.GetAddressOf())) && SUCCEEDED(device->CreateQuery(&query_desc, query.GetAddressOf())));
      const auto rows = MakeBuffer(second.data(), sizeof(second), D3D11_BIND_CONSTANT_BUFFER);
      context->VSSetConstantBuffers(0, 1, rows.GetAddressOf());
      context->VSSetShaderResources(4, 1, normals.GetAddressOf());
      context->OMSetDepthStencilState(state.Get(), 0);
      context->VSSetShader(shader.shader.Get(), nullptr, 0);
      context->Begin(query.Get());
      context->DrawInstanced(2048 * 3, static_cast<UINT>(patches.size()), 0, 0);
      context->End(query.Get());
      uint64_t passed = 0;
      while (context->GetData(query.Get(), &passed, sizeof(passed), 0) != S_OK) Sleep(0);
      return passed;
    };
    const uint64_t own = count(game, D3D11_COMPARISON_EQUAL);
    const uint64_t twin = count(colour, D3D11_COMPARISON_EQUAL);
    std::printf("REPORT %s%s: the game's own colour pass meets %llu of its %llu pixels with EQUAL\n", name.c_str(), (hashed ? " with its own sway" : ""), twin, own);
    BeginFrame(view(.05), {.1f, -.3f});
    draw_frame(second, nullptr);
    ExpectZero(name + (hashed ? " with its own sway" : ""));
  }
}

// ---- what is bound -------------------------------------------------------------------------------------------------------
static std::vector<uint64_t> Bound() {
  std::vector<uint64_t> state;
  const auto keep = [&](IUnknown* object) {
    state.push_back(reinterpret_cast<uint64_t>(object));
    if (object != nullptr) object->Release();
  };
  ID3D11VertexShader* vertex = nullptr;
  ID3D11PixelShader* pixel = nullptr;
  ID3D11ComputeShader* compute = nullptr;
  context->VSGetShader(&vertex, nullptr, nullptr);
  context->PSGetShader(&pixel, nullptr, nullptr);
  context->CSGetShader(&compute, nullptr, nullptr);
  keep(vertex);
  keep(pixel);
  keep(compute);
  std::array<ID3D11ShaderResourceView*, 128> views = {};
  context->VSGetShaderResources(0, 128, views.data());
  for (auto* view : views) keep(view);
  context->PSGetShaderResources(0, 128, views.data());
  for (auto* view : views) keep(view);
  context->CSGetShaderResources(0, 128, views.data());
  for (auto* view : views) keep(view);
  std::array<ID3D11Buffer*, 14> buffers = {};
  std::array<UINT, 14> firsts = {};
  std::array<UINT, 14> counts = {};
  const auto constants = [&] {
    for (size_t slot = 0; slot < buffers.size(); ++slot) {
      if (buffers[slot] != nullptr) state.insert(state.end(), {firsts[slot], counts[slot]});
      keep(buffers[slot]);
    }
  };
  context1->VSGetConstantBuffers1(0, 14, buffers.data(), firsts.data(), counts.data());
  constants();
  context1->PSGetConstantBuffers1(0, 14, buffers.data(), firsts.data(), counts.data());
  constants();
  context1->CSGetConstantBuffers1(0, 14, buffers.data(), firsts.data(), counts.data());
  constants();
  std::array<ID3D11UnorderedAccessView*, 8> uavs = {};
  context->CSGetUnorderedAccessViews(0, 8, uavs.data());
  for (auto* uav : uavs) keep(uav);
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  context->OMGetRenderTargets(8, targets.data(), &depth);
  for (auto* target : targets) keep(target);
  keep(depth);
  ID3D11DepthStencilState* depth_state = nullptr;
  UINT reference_value = 0;
  context->OMGetDepthStencilState(&depth_state, &reference_value);
  keep(depth_state);
  state.push_back(reference_value);
  ID3D11BlendState* blend = nullptr;
  std::array<float, 4> factor = {};
  UINT mask = 0;
  context->OMGetBlendState(&blend, factor.data(), &mask);
  keep(blend);
  for (const float value : factor) state.push_back(std::bit_cast<uint32_t>(value));
  state.push_back(mask);
  D3D11_VIEWPORT viewport = {};
  UINT count = 1;
  context->RSGetViewports(&count, &viewport);
  state.insert(state.end(), {std::bit_cast<uint32_t>(viewport.TopLeftX), std::bit_cast<uint32_t>(viewport.TopLeftY), std::bit_cast<uint32_t>(viewport.Width)});
  return state;
}

// ---- banners -------------------------------------------------------------------------------------------------------------
struct BannerVertex {
  std::array<float, 3> position = {};
  std::array<int16_t, 2> normal = {};
  std::array<float, 2> texcoord = {};
};
static_assert(sizeof(BannerVertex) == 24);
struct Banner {
  std::array<float, 3> place = {};
  float angle = 0;
  int colour = 0;
  const Banner* last = nullptr;
};
static void TestBanners() {
  constexpr uint32_t HASH = 0xB6E1E42E;
  auto& game = Game(HASH, {{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                           {"NORMAL", 0, DXGI_FORMAT_R16G16_SNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                           {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0}});
  // 420 indices: 14 x 5 fields of a cloth of 15 x 6 vertices.
  std::vector<uint16_t> indices;
  for (uint16_t y = 0; y < 5; ++y) {
    for (uint16_t x = 0; x < 14; ++x) {
      const uint16_t corner = static_cast<uint16_t>((y * 15) + x);
      for (const int step : {0, 1, 15, 1, 16, 15}) indices.push_back(static_cast<uint16_t>(corner + step));
    }
  }
  REQUIRE(indices.size() == 420);
  const auto index_buffer = MakeBuffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
  constexpr UINT BASE = 37;
  const auto cloth = [&](float phase) {
    std::vector<BannerVertex> vertices(BASE + 90);  // its end is the buffer's end: 420 vertices would leave it
    for (UINT index = 0; index < 90; ++index) {
      const float x = static_cast<float>(index % 15) * .12f;
      vertices[BASE + index].position = {x, 2.5f + (static_cast<float>(index / 15) * .25f), .25f * std::sin((x * 4.f) + phase) * x};
    }
    return MakeBuffer(vertices.data(), vertices.size() * sizeof(BannerVertex), D3D11_BIND_VERTEX_BUFFER);
  };
  const auto matrices = [](const std::vector<Banner>& banners, bool last) {
    std::vector<Matrix> rows;
    for (const auto& banner : banners) {
      const Banner& from = (last && banner.last != nullptr) ? *banner.last : banner;
      const float c = std::cos(from.angle);
      const float s = std::sin(from.angle);
      rows.push_back({{c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, from.place[0], from.place[1], from.place[2], 1}});
    }
    return MakeStructured(rows, 64);
  };
  const auto draw_frame = [&](const std::vector<Banner>& banners, float phase, float last_phase, bool compare) {
    std::vector<std::array<float, 6>> records;
    for (const auto& banner : banners) records.push_back({Random(0.f, 1.f), 0.f, .2f * static_cast<float>(banner.colour), .5f, .1f, 1.f});
    const auto table = matrices(banners, false);
    const auto record_table = MakeStructured(records, 24);
    auto vertices = cloth(phase);
    kept_tables.push_back({.entries = table, .matrices = record_table, .bones = {.buffer = vertices}});
    const auto rows = ViewProjection(current_view);
    const auto constants = MakeBuffer(rows.data(), sizeof(rows), D3D11_BIND_CONSTANT_BUFFER);
    const UINT stride = sizeof(BannerVertex);
    const UINT offset = 0;
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetInputLayout(game.layout.Get());
    context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->VSSetShader(game.shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->VSSetShaderResources(0, 1, table.view.GetAddressOf());
    context->PSSetShaderResources(2, 1, record_table.view.GetAddressOf());
    const UINT instances = static_cast<UINT>(banners.size());
    const auto draw = [&] { context->DrawIndexedInstanced(420, instances, 0, BASE, 0); };
    // The compute stage's too: the search for each banner's last one runs between the game's draws.
    const UINT first_constant = 16;
    const UINT constant_count = 16;
    const std::vector<float> many(256);
    const auto other_constants = MakeBuffer(many.data(), 1024, D3D11_BIND_CONSTANT_BUFFER);
    for (UINT slot = 0; slot < 5; ++slot) context->CSSetShaderResources(slot, 1, record_table.view.GetAddressOf());
    context1->CSSetConstantBuffers1(0, 1, other_constants.GetAddressOf(), &first_constant, &constant_count);
    const auto bound = Bound();
    Command(HASH, action::DrawIndexedArguments{.index_count = 420, .instance_count = instances, .vertex_offset = BASE}, draw);
    if (!compare) return;
    Check(Bound() == bound, "T9: the banners' draw leaves every binding as it was");
    const auto now = StreamOut(game, size_t{420} * instances, draw);
    const auto last_table = matrices(banners, true);
    const auto last_rows = ViewProjection(last_view);
    const auto last_constants = MakeBuffer(last_rows.data(), sizeof(last_rows), D3D11_BIND_CONSTANT_BUFFER);
    context->VSSetConstantBuffers(0, 1, last_constants.GetAddressOf());
    context->VSSetShaderResources(0, 1, last_table.view.GetAddressOf());
    const auto moved = StreamOut(game, size_t{420} * instances, draw);  // this frame's cloth: a new banner's
    const auto last_vertices = cloth(last_phase);
    context->IASetVertexBuffers(0, 1, last_vertices.GetAddressOf(), &stride, &offset);
    auto before = StreamOut(game, size_t{420} * instances, draw);
    for (size_t banner = 0; banner < banners.size(); ++banner) {
      if (banners[banner].last == nullptr) std::copy_n(moved.begin() + static_cast<ptrdiff_t>(banner * 420), 420, before.begin() + static_cast<ptrdiff_t>(banner * 420));
    }
    triangles.clear();
    KeepTriangles(now, before, [&](size_t triangle) { return static_cast<uint8_t>(banners[triangle / 140].last == nullptr ? 2 : 0); }, true);
  };
  std::vector<Banner> first;
  for (int index = 0; index < 20; ++index) {
    first.push_back({.place = {884.f + (static_cast<float>(index % 5) * 8.f), 2.f, 722.f + (static_cast<float>(index / 5) * 9.f)}, .angle = Random(-.5f, .5f), .colour = index % 2});
  }
  std::vector<Banner> second;
  for (const auto& banner : first) {
    second.push_back(banner);
    second.back().last = &banner;
    second.back().place[0] += .3f;
    second.back().angle += .05f;
  }
  // A new one 1.5 m beside an old one, of its colour; another where an old one of the other colour stood just now.
  second.push_back({.place = {first[2].place[0] + 1.5f, 2.f, first[2].place[2] - .5f}, .colour = first[2].colour});
  second[7].colour = 1 - second[7].colour;
  second[7].last = nullptr;
  std::ranges::shuffle(second, random_engine);
  BeginFrame(Camera(0, 0), {.31f, -.22f});
  draw_frame(first, 0.f, 0.f, false);
  BeginFrame(Camera(.2, .003), {-.44f, .27f});
  draw_frame(second, .6f, 0.f, true);
  Compare("banners T8", .02, 1. / 1024.);
}

// ---- cost and bindings ---------------------------------------------------------------------------------------------------
static void TestBindings() {
  // Every slot ours take holds something of the game's, the constants with an offset.
  MakeArmy(12);
  std::vector<Body> bodies;
  for (size_t index = 0; index < 48; ++index) bodies.push_back(MakeBody(index % 24));
  const std::vector<Matrix> rows(4);
  const auto view = MakeStructured(rows, 64);
  const std::vector<float> many(256);
  const auto buffer = MakeBuffer(many.data(), 1024, D3D11_BIND_CONSTANT_BUFFER);
  size_t draws = 0;
  size_t changed = 0;
  // The last frame's with a pixel shader nobody knows: the game's own draws.
  for (int frame = 0; frame < 4; ++frame) {
    BeginFrame(Camera(.1 * frame, 0), {.2f, .1f});
    for (UINT slot = 20; slot < 29; ++slot) context->VSSetShaderResources(slot, 1, view.view.GetAddressOf());
    for (UINT slot = 0; slot < 5; ++slot) context->CSSetShaderResources(slot, 1, view.view.GetAddressOf());
    const UINT first = 16;
    const UINT count = 16;
    for (const UINT slot : {9u, 10u}) context1->VSSetConstantBuffers1(slot, 1, buffer.GetAddressOf(), &first, &count);
    context1->PSSetConstantBuffers1(9, 1, buffer.GetAddressOf(), &first, &count);
    context1->CSSetConstantBuffers1(0, 1, buffer.GetAddressOf(), &first, &count);
    const std::array<float, 4> factor = {.1f, .2f, .3f, .4f};
    context->OMSetBlendState(no_colour.Get(), factor.data(), 0x7FFFFFFFu);
    context->OMSetDepthStencilState(depth_write.Get(), 3);
    // Around our callback alone: the test's own draws bind other things.
    std::vector<Body> one = bodies;
    kept_tables.push_back(MakeTables({&one[0], &one[1]}, [](const Body& body) { return body.pose; }, 4));
    BindTables(kept_tables.back());
    const UINT stride = sizeof(SoldierVertex);
    const UINT offset = 0;
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetVertexBuffers(0, 1, army.vertices.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(army.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    for (size_t mesh = 0; mesh < 12; ++mesh) {
      ID3D11Buffer* constants = UploadUnitRow({});
      auto& game = SoldierShader(army.meshes[mesh]);
      context->IASetInputLayout(game.layout.Get());
      context->VSSetShader(game.shader.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, &constants);
      BindPixelShader(army.meshes[mesh]);
      if (frame == 3) NamePixelShader(0x12345678);
      const auto before = Bound();
      const auto& part = army.meshes[mesh];
      Command(part.shader->hash, action::DrawIndexedArguments{.index_count = part.indices, .instance_count = 2, .first_index = part.first_index, .vertex_offset = part.base_vertex},
              [&] { context->DrawIndexedInstanced(part.indices, 2, part.first_index, part.base_vertex, 0); });
      if (Fault("unbound")) {
        ID3D11ShaderResourceView* nothing = nullptr;
        context->VSSetShaderResources(24, 1, &nothing);
      }
      ++draws;
      changed += Bound() != before ? 1 : 0;
    }
    Check((unit::Target(dlaa::internal::state.frame) != nullptr) == (frame < 3) && unit::internal::state.drawn.size() == 12, std::format("T9: frame {}: {}, {} draws' soldiers kept", frame, (frame < 3 ? "motion written" : "no motion with an unknown pixel shader"), unit::internal::state.drawn.size()));
    EndFrame();
  }
  Check(draws == 48 && changed == 0, std::format("T9: {} draws, {} left another binding behind", draws, changed));
}
static void TestCost() {
  width = 3840;
  height = 2160;
  MakeTargets();
  MakeArmy(90);
  std::vector<Body> bodies;
  for (size_t index = 0; index < 5500; ++index) bodies.push_back(MakeBody(index % 24));
  const D3D11_QUERY_DESC stamp = {.Query = D3D11_QUERY_TIMESTAMP};
  const D3D11_QUERY_DESC disjoint = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  // Off, on, on with every draw's row copied on the card, on with the same soldiers in 24 draws.
  std::array<std::vector<double>, 4> card;
  std::array<std::vector<double>, 4> thread;
  for (int frame = 0; frame < 96; ++frame) {
    const int on = frame / 24;
    if (frame % 24 == 0) SeeUploads(on != 2);
    dlaa::sliders.object_motion = (on != 0 ? 1.f : 0.f);
    BeginFrame(Camera(.05 * frame, 0), {.1f, .2f});
    std::array<ComPtr<ID3D11Query>, 3> queries;
    for (size_t index = 0; index < 3; ++index) REQUIRE(SUCCEEDED(device->CreateQuery((index == 2 ? &disjoint : &stamp), queries[index].GetAddressOf())));
    context->Begin(queries[2].Get());
    context->End(queries[0].Get());
    render_thread_ms = 0;
    DrawArmy(bodies, false, (on == 3 ? 1000 : 22));
    const auto start = std::chrono::steady_clock::now();
    EndFrame();
    render_thread_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    context->End(queries[1].Get());
    context->End(queries[2].Get());
    std::array<uint64_t, 2> stamps = {};
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT rate = {};
    while (context->GetData(queries[2].Get(), &rate, sizeof(rate), 0) != S_OK) Sleep(0);
    for (size_t index = 0; index < 2; ++index) {
      while (context->GetData(queries[index].Get(), &stamps[index], 8, 0) != S_OK) Sleep(0);
    }
    if (frame % 24 < 5 || rate.Disjoint != FALSE) continue;
    card[on].push_back(static_cast<double>(stamps[1] - stamps[0]) * 1000. / static_cast<double>(rate.Frequency));
    thread[on].push_back(render_thread_ms);
  }
  const auto middle = [](std::vector<double> values) {
    std::ranges::sort(values);
    return values.empty() ? 0. : values[values.size() / 2];
  };
  std::printf("REPORT T9 4K, 5,500 soldiers, 90 triangles each, about 250 draws: card %.3f -> %.3f ms, render thread %.3f -> %.3f ms (off -> on); every row copied on the card: %.3f, %.3f; in 24 draws: %.3f, %.3f\n",
              middle(card[0]), middle(card[1]), middle(thread[0]), middle(thread[1]), middle(card[2]), middle(thread[2]), middle(card[3]), middle(thread[3]));
  Check(unit::internal::state.soldier_count == 5500, std::format("T9: {} soldiers in {} draws took part", unit::internal::state.soldier_count, unit::internal::state.drawn.size()));
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 3);
  shader_folder = argv[1];
  source_folder = argv[2];
  if (argc > 3) fault = argv[3];
  ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  REQUIRE(adapter);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  UINT flags = Fault("cost") ? 0u : UINT{D3D11_CREATE_DEVICE_DEBUG};
  HRESULT made = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf());
  Check(SUCCEEDED(made), Fault("cost") ? "a device without the debug layer" : "the debug layer is there");
  if (FAILED(made)) REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())));
  REQUIRE(SUCCEEDED(context.As(&context1)));
  if (SUCCEEDED(device.As(&messages))) messages->SetMessageCountLimit(100000);
  mock_device.native = device;
  list.native = context;
  list.owner = &mock_device;
  dlaa::sliders.method = 5.f;
  dlaa::sliders.object_motion = 1.f;
  MakeTargets();
  const D3D11_DEPTH_STENCIL_DESC write = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&write, depth_write.GetAddressOf())));
  const D3D11_RASTERIZER_DESC raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  REQUIRE(SUCCEEDED(device->CreateRasterizerState(&raster, no_cull.GetAddressOf())));
  const D3D11_BLEND_DESC blend = {.RenderTarget = {{.SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD}}};
  REQUIRE(SUCCEEDED(device->CreateBlendState(&blend, no_colour.GetAddressOf())));
  // The cut-out: a third of the pixels, in a pattern that isn't the triangles'.
  const char* pixel = "void main(float4 at : SV_Position) { if ((uint(at.x) + uint(at.y)) % 3 == 0) discard; }";
  ComPtr<ID3DBlob> code;
  REQUIRE(SUCCEEDED(D3DCompile(pixel, std::strlen(pixel), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, code.GetAddressOf(), nullptr)));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, game_pixel.GetAddressOf())));

  // A fault in a shader: the module's objects are made, then its text compiled here takes their place.
  REQUIRE(unit::internal::MakeObjects(context.Get()));
  const auto plant = [] {
    bool shaders = false;
    for (const auto& edit : EDITS) shaders = shaders || Fault(edit.fault);
    if (!shaders) return;
    auto& state = unit::internal::state;
    for (size_t index = 0; index < unit::SHADERS.size(); ++index) {
      const uint32_t hash = unit::SHADERS[index].hash;
      const std::string name = (index < 12) ? std::format("motion_unit_{:08X}.vs_5_0.hlsl", hash) : ((index == 12) ? "motion_banner.vs_5_0.hlsl" : std::format("motion_grass_{:08X}.vs_5_0.hlsl", hash));
      const auto blob = Compile(name, "vs_5_0");
      REQUIRE(SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, state.vertex_shaders[index].ReleaseAndGetAddressOf())));
    }
    for (size_t index = 0; index < unit::SOLDIER_PIXEL_SHADERS.size(); ++index) {
      const auto blob = Compile(std::format("motion_unit_{:08X}.ps_5_0.hlsl", unit::SOLDIER_PIXEL_SHADERS[index].hash), "ps_5_0");
      REQUIRE(SUCCEEDED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, state.soldier_pixel_shaders[index].ReleaseAndGetAddressOf())));
    }
    for (const auto& [name, shader] : {std::pair{"motion_unit_entries.cs_5_0.hlsl", std::addressof(state.entries_shader)}, std::pair{"motion_unit_twins.cs_5_0.hlsl", std::addressof(state.twins_shader)},
                                       std::pair{"motion_banner_match.cs_5_0.hlsl", std::addressof(state.match_shader)}}) {
      const auto blob = Compile(name, "cs_5_0");
      REQUIRE(SUCCEEDED(device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, shader->ReleaseAndGetAddressOf())));
    }
  };
  plant();
  current_view = Camera(0, 0);
  if (Fault("cost")) {
    TestCost();
  } else {
    TestSoldiers();
    TestBindings();
    MakeArmy(40);
    TestBanners();
    // Each depth build with its colour twin (position_sums.py's sums of both listings are equal); a planted fault needs one.
    for (const auto& [depth, colour] : {std::pair{0x1839A2B1u, 0x52F0A4C0u}, std::pair{0x826801BFu, 0x4924C5B3u}, std::pair{0x04E771DFu, 0x5FCD386Cu}, std::pair{0x5BEFF427u, 0xCC8EBFC5u},
                                        std::pair{0x042BA9A4u, 0xEB0971B3u}, std::pair{0x5ED0AC07u, 0x66EEA96Bu}, std::pair{0x94FB8B52u, 0xDAE92850u}, std::pair{0xA89883E8u, 0x671B29ECu}}) {
      TestGrass(depth, colour);
      if (!fault.empty()) break;
    }
    TestTables();
  }
  for (const auto& edit : EDITS) {
    if (Fault(edit.fault)) Check(edited, "the fault's text was found");
  }
  if (messages) {
    const UINT64 count = messages->GetNumStoredMessages();
    size_t bad = 0;
    for (UINT64 index = 0; index < count; ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> room(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(room.data());
      if (FAILED(messages->GetMessage(index, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      if (++bad <= 6) std::printf("debug layer: %s\n", message->pDescription);
    }
    Check(bad == 0, std::format("T9: the debug layer has {} errors or warnings", bad));
  }
  std::printf("%s (%d failed)%s%s\n", (failures == 0 ? "PASS" : "FAIL"), failures, (fault.empty() ? "" : (Fault("cost") ? ": the " : " with the fault ")), fault.c_str());
  return failures == 0 ? 0 : 1;
}
