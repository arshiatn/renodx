// The host side of twattila's AO pass (ao_pass.hpp), AO filter (ao_filter.hpp) and reflections' pyramid and resolve
// (ssr_hiz.hpp) on a D3D11 device, with ReShade's command list mocked:
// 1. Reflections, the depth at t1 (Rome II's slot) and nothing at t3: between the hooks the draw has the pyramid at t10 and
//    the hit target third; after them the game's view at t10, all 8 of its targets and its depth-stencil are bound again,
//    the resolve ran (it found the depth at t1), the compute stage holds what it held and no game object gained a
//    reference. With the march off t10 is empty in the draw and the game's again after it.
// 2. The AO filter: the compute stage's bindings (t0-t2, b0-b3, u0, s0) and the references as before, with and without a
//    sun mapping; the compared view is let go at the next present.
// 3. The AO pass, settings of 20 bytes against a page that cannot be read: the buffer at b13 holds them and zeros; the
//    game's shader, b13 and targets are back after the draw.
// 4. A shader that the device refuses: the game's draw as it was, one line in the log with the HRESULT over 3 draws, no
//    entry kept; then the right bytes are drawn.
// 5. Update's noise frame: below 0, whole, new every present under Ray Reconstruction whatever the rows say; 0-63 with
//    Temporal Smoothing without it; 0 without either and with the bitmask off.
// 6. ssao00 (the replaced HBAO): its test of the rays' ambient occlusion branches and returns before the first loop.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/ao_filter.hpp"
#include "src/games/twattila/ao_pass.hpp"
#include "src/games/twattila/ssr_hiz.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace action = renodx::utils::command_action;
namespace ao = twattila::ao_pass;
namespace filter = twattila::ao_filter;
namespace ssr = twattila::ssr_hiz;

extern "C" __declspec(dllexport) const char* const NAME = "AO and reflection passes test";

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;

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

void Require(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAIL setup: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
  std::exit(1);
}

ULONG References(IUnknown* object) {
  object->AddRef();
  return object->Release();
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT bind) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
  Require(device->CreateTexture2D(&desc, nullptr, &made.texture), "texture");
  if ((bind & D3D11_BIND_SHADER_RESOURCE) != 0) Require(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv), "view");
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) Require(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv), "target");
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) Require(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav), "unordered access view");
  return made;
}

ComPtr<ID3D11Buffer> MakeConstants(UINT bytes) {
  const std::vector<float> values(bytes / 4, 0.5f);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  Require(device->CreateBuffer(&desc, &init, &buffer), "constants");
  return buffer;
}

std::vector<uint8_t> ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  const UINT bytes = desc.ByteWidth;
  desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Require(device->CreateBuffer(&desc, nullptr, &staging), "staging");
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
  const auto* data = static_cast<const uint8_t*>(mapped.pData);
  std::vector<uint8_t> read(data, data + bytes);
  context->Unmap(staging.Get(), 0);
  return read;
}

// The game's own objects in the compute stage's t0-t3, b0-b3, u0, s0 and shader.
struct ComputeScene {
  ComPtr<ID3D11ComputeShader> shader;
  std::array<Texture, 4> views;
  std::array<ComPtr<ID3D11Buffer>, 4> constants;
  Texture output = Make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11SamplerState> sampler;
  std::vector<IUnknown*> objects;
  std::vector<ULONG> references;

  ComputeScene() {
    constexpr const char* SOURCE = "RWTexture2D<float> u : register(u0); [numthreads(1, 1, 1)] void main() { u[uint2(0, 0)] = 1; }";
    ComPtr<ID3DBlob> code;
    Require(D3DCompile(SOURCE, std::strlen(SOURCE), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, nullptr), "compute shader");
    Require(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "compute shader");
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP};
    Require(device->CreateSamplerState(&sampler_desc, &sampler), "sampler");
    context->CSSetShader(shader.Get(), nullptr, 0);
    for (UINT slot = 0; slot < 4; ++slot) {
      views[slot] = Make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
      constants[slot] = MakeConstants(64);
      context->CSSetShaderResources(slot, 1, views[slot].srv.GetAddressOf());
      context->CSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
      objects.insert(objects.end(), {views[slot].srv.Get(), constants[slot].Get()});
    }
    context->CSSetUnorderedAccessViews(0, 1, output.uav.GetAddressOf(), nullptr);
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    objects.insert(objects.end(), {shader.Get(), output.uav.Get(), sampler.Get()});
    for (IUnknown* object : objects) references.push_back(References(object));
  }

  // How many slots hold another object than the game's, and how many of its objects have another count.
  [[nodiscard]] std::array<size_t, 2> Changed() const {
    size_t slots = 0;
    {
      ComPtr<ID3D11ComputeShader> now_shader;
      context->CSGetShader(&now_shader, nullptr, nullptr);
      slots += now_shader != shader;
      for (UINT slot = 0; slot < 4; ++slot) {
        ComPtr<ID3D11ShaderResourceView> view;
        context->CSGetShaderResources(slot, 1, &view);
        ComPtr<ID3D11Buffer> buffer;
        context->CSGetConstantBuffers(slot, 1, &buffer);
        slots += (view != views[slot].srv) + (buffer != constants[slot]);
      }
      ComPtr<ID3D11UnorderedAccessView> uav;
      context->CSGetUnorderedAccessViews(0, 1, &uav);
      ComPtr<ID3D11SamplerState> now_sampler;
      context->CSGetSamplers(0, 1, &now_sampler);
      slots += (uav != output.uav) + (now_sampler != sampler);
    }
    size_t counts = 0;
    for (size_t index = 0; index < objects.size(); ++index) counts += References(objects[index]) != references[index];
    return {slots, counts};
  }
};

using Targets = std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT>;

Targets BoundTargets(ComPtr<ID3D11DepthStencilView>* depth = nullptr) {
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> bound = {};
  ComPtr<ID3D11DepthStencilView> stencil;
  context->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), &stencil);
  Targets targets;
  for (size_t index = 0; index < bound.size(); ++index) targets[index].Attach(bound[index]);
  if (depth != nullptr) *depth = stencil;
  return targets;
}

ComPtr<ID3D11ShaderResourceView> BoundView(UINT slot) {
  ComPtr<ID3D11ShaderResourceView> view;
  context->PSGetShaderResources(slot, 1, &view);
  return view;
}

void TestReflections(reshade::api::command_list* cmd_list) {
  context->ClearState();
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  constexpr FLOAT HALF_WAY[4] = {0.5f, 0.f, 0.f, 0.f};
  context->ClearRenderTargetView(depth.rtv.Get(), HALF_WAY);
  const Texture at_t10 = Make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  std::array<Texture, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> target_pointers = {};
  for (size_t index = 0; index < targets.size(); ++index) {
    targets[index] = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    target_pointers[index] = targets[index].rtv.Get();
  }
  const Texture stencil = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL);
  ComPtr<ID3D11DepthStencilView> stencil_view;
  Require(device->CreateDepthStencilView(stencil.texture.Get(), nullptr, &stencil_view), "depth-stencil");
  const ComPtr<ID3D11Buffer> camera = MakeConstants(512);
  context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
  context->PSSetShaderResources(1, 1, depth.srv.GetAddressOf());
  context->PSSetShaderResources(10, 1, at_t10.srv.GetAddressOf());
  context->OMSetRenderTargets(static_cast<UINT>(target_pointers.size()), target_pointers.data(), stencil_view.Get());
  const ComputeScene compute;
  std::vector<IUnknown*> objects = {depth.srv.Get(), at_t10.srv.Get(), stencil_view.Get(), camera.Get()};
  objects.insert(objects.end(), target_pointers.begin(), target_pointers.end());
  std::vector<ULONG> references;
  for (IUnknown* object : objects) references.push_back(References(object));

  auto& runtime = ssr::internal::runtime;
  for (const bool march : {true, false, true}) {
    ssr::Update(true, true, 1);
    runtime.history_valid = false;
    ssr::OnReflectionDraw(cmd_list, 1, march);
    const Targets during = BoundTargets();
    const bool drawn_right = march ? (BoundView(10) == runtime.objects.pyramid && during[0] == targets[0].rtv && during[1] == targets[1].rtv && during[2] == runtime.objects.hit_rtv)
                                   : (!BoundView(10) && during[2] == targets[2].rtv);
    ssr::OnReflectionDrawn(cmd_list);
    ComPtr<ID3D11DepthStencilView> stencil_after;
    const Targets after = BoundTargets(&stencil_after);
    size_t lost = stencil_after != stencil_view;
    for (size_t index = 0; index < after.size(); ++index) lost += after[index] != targets[index].rtv;
    Check(drawn_right, "1 march %d: the draw has the pyramid at t10 and the hit target third, or neither", march);
    Check(lost == 0 && BoundView(10) == at_t10.srv, "1 march %d: %zu of the game's 8 targets and depth-stencil not bound again (bar 0), its view at t10 is", march, lost);
    Check(runtime.history_valid == march, "1 march %d: the resolve %s (the depth at t1, none at t3)", march, runtime.history_valid ? "ran" : "did not run");
  }
  const auto [slots, counts] = compute.Changed();
  size_t leaked = 0;
  for (size_t index = 0; index < objects.size(); ++index) leaked += References(objects[index]) != references[index];
  Check(slots == 0 && counts == 0 && leaked == 0, "1 %zu compute slots hold another object, %zu and %zu of the game's objects another reference count (bar 0)", slots, counts, leaked);
}

void TestFilter(mock::Device* game_device) {
  context->ClearState();
  const Texture game_ao = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Buffer> camera = MakeConstants(512);
  const ComPtr<ID3D11Buffer> mapping = MakeConstants(64);
  const ComputeScene compute;
  const ULONG view_references = References(game_ao.srv.Get());
  auto& runtime = filter::internal::runtime;
  runtime.settings = {.temporal = true, .denoise = true};
  Check(filter::internal::Prepare(device.Get(), WIDTH, HEIGHT), "2 the filter's objects");
  for (ID3D11Buffer* sun_mapping : {mapping.Get(), static_cast<ID3D11Buffer*>(nullptr)}) {
    filter::internal::Filter(context.Get(), game_ao.srv.Get(), depth.srv.Get(), false, camera.Get(), sun_mapping);
    const auto [slots, counts] = compute.Changed();
    Check(slots == 0 && counts == 0, "2 sun mapping %d: %zu compute slots hold another object, %zu of the game's objects another reference count (bar 0)", sun_mapping != nullptr, slots, counts);
  }
  runtime.game_ao = game_ao.srv;
  mock::Swapchain swapchain;
  swapchain.owner = game_device;
  filter::Update(&swapchain, {.temporal = true});
  Check(References(game_ao.srv.Get()) == view_references, "2 the next present lets the compared view go");
}

// The AO draw's scene: the game's target, shader, settings buffer, depth and camera.
void TestAmbientOcclusion(mock::CommandList* cmd_list) {
  context->ClearState();
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE);
  const ComPtr<ID3D11Buffer> camera = MakeConstants(512);
  const ComPtr<ID3D11Buffer> game_settings = MakeConstants(64);
  ComPtr<ID3D11PixelShader> game_shader;
  Require(device->CreatePixelShader(__0xBD389EF1.data(), __0xBD389EF1.size(), nullptr, &game_shader), "the replaced HBAO");
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  context->PSSetShader(game_shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, depth.srv.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
  context->PSSetConstantBuffers(13, 1, game_settings.GetAddressOf());

  // Settings that end where the next page cannot be read.
  constexpr UINT PAGE = 4096;
  constexpr UINT SETTINGS_SIZE = 20;
  auto* pages = static_cast<uint8_t*>(VirtualAlloc(nullptr, 2 * PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  DWORD before = 0;
  Require((pages != nullptr && VirtualProtect(pages + PAGE, PAGE, PAGE_NOACCESS, &before) != FALSE) ? S_OK : E_OUTOFMEMORY, "pages");
  uint8_t* settings = pages + PAGE - SETTINGS_SIZE;
  for (UINT byte = 0; byte < SETTINGS_SIZE; ++byte) settings[byte] = static_cast<uint8_t>(byte + 1);
  auto& runtime = ao::internal::runtime;
  runtime.settings = settings;
  runtime.settings_size = SETTINGS_SIZE;
  ao::Update(true, false, 1.f, false);

  const auto run = [&](const ao::AmbientOcclusionDraw& draw) {
    action::CommandContext<action::DrawArguments> command = {.cmd_list = cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &draw};
    const auto result = ao::OnAmbientOcclusionDraw.template operator()<ao::AmbientOcclusionDraw>(command);
    ComPtr<ID3D11PixelShader> shader;
    context->PSGetShader(&shader, nullptr, nullptr);
    ComPtr<ID3D11Buffer> buffer;
    context->PSGetConstantBuffers(13, 1, &buffer);
    const std::vector<uint8_t> bytes = ReadBuffer(buffer.Get());
    if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
    return std::pair{shader != game_shader, bytes};
  };
  const auto back = [&] {
    ComPtr<ID3D11PixelShader> shader;
    context->PSGetShader(&shader, nullptr, nullptr);
    ComPtr<ID3D11Buffer> buffer;
    context->PSGetConstantBuffers(13, 1, &buffer);
    return shader == game_shader && buffer == game_settings && BoundTargets()[0] == target.rtv;
  };

  const ao::AmbientOcclusionDraw right = {.shader_hash = 0xBD389EF1, .bitmask = __ao_bitmask};
  const auto [own, bytes] = run(right);
  size_t wrong = 0;
  for (size_t byte = 0; byte < bytes.size(); ++byte) wrong += bytes[byte] != (byte < SETTINGS_SIZE ? byte + 1 : 0);
  Check(own && bytes.size() == 32 && wrong == 0, "3 20 bytes of settings before an unreadable page: b13 has %zu bytes, %zu wrong (bar 32, 0)", bytes.size(), wrong);
  Check(back(), "3 the game's shader, b13 and target after the draw");

  // A shader no device takes.
  const std::vector<uint8_t> garbage(64, 0xAB);
  const ao::AmbientOcclusionDraw broken = {.shader_hash = 0xBD389EF1, .bitmask = garbage};
  log_lines.clear();
  bool drew = false;
  for (int draw = 0; draw < 3; ++draw) drew = run(broken).first || drew;
  size_t kept = 0;
  for (const auto& shader : runtime.objects.shaders) kept += shader.bytecode == garbage.data() || !shader.shader;
  const bool named = log_lines.size() == 1 && log_lines[0].find("ao_bitmask (0x8") != std::string::npos;
  Check(!drew && back() && kept == 0 && named, "4 a refused shader: drawn %d, %zu entries kept, %zu lines in 3 draws (bar 0, 0, 1): %s", drew, kept, log_lines.size(), log_lines.empty() ? "" : log_lines[0].c_str());
  Check(run(right).first, "4 the right bytes are drawn after it");
  runtime.settings = nullptr;
  VirtualFree(pages, 0, MEM_RELEASE);
}

void TestNoiseFrame() {
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.reconstructing = true;
  for (const bool temporal : {false, true}) {
    std::set<float> seen;
    bool whole = true;
    for (int frame = 0; frame < 256; ++frame) {
      const float noise = ao::Update(true, temporal, 1.f, temporal);
      whole = whole && noise < 0.f && noise == std::floor(noise) && noise >= -1048576.f;
      seen.insert(noise);
    }
    Check(whole && seen.size() == 256, "5 Ray Reconstruction, Temporal Smoothing %d: %zu different frames in 256 presents, whole and below 0", temporal, seen.size());
  }
  Check(ao::Update(false, true, 1.f, true) == 0.f, "5 Ray Reconstruction, no bitmask: 0");
  bridge.reconstructing = false;
  std::set<float> seen;
  for (int frame = 0; frame < 256; ++frame) seen.insert(ao::Update(true, true, 1.f, true));
  Check(seen.size() == 64 && *seen.begin() == 0.f && *seen.rbegin() == 63.f, "5 without it, Temporal Smoothing: %zu frames, %.0f to %.0f (bar 64, 0, 63)", seen.size(), *seen.begin(), *seen.rbegin());
  Check(ao::Update(true, false, 1.f, true) == 0.f && ao::Update(false, true, 1.f, true) == 0.f, "5 without Temporal Smoothing or the bitmask: 0");
}

void TestReplacedHbao() {
  ComPtr<ID3DBlob> listing;
  Require(D3DDisassemble(__0xBD389EF1.data(), __0xBD389EF1.size(), 0, nullptr, &listing), "ssao00");
  std::istringstream lines(std::string(static_cast<const char*>(listing->GetBufferPointer()), listing->GetBufferSize()));
  int line_number = 0, returned = 0, looped = 0;
  for (std::string line; std::getline(lines, line);) {
    ++line_number;
    std::istringstream words(line);
    std::string operation;
    words >> operation;
    if (operation == "ret" && returned == 0) returned = line_number;
    if (operation == "loop" && looped == 0) looped = line_number;
  }
  Check(returned != 0 && returned < looped, "6 ssao00: the first return at line %d, the march's loop at %d", returned, looped);
}

}  // namespace

int main() {
  Require(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "device");
  mock::Device game_device;
  game_device.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &game_device;
  cmd_list.native = context;
  TestReflections(&cmd_list);
  TestFilter(&game_device);
  TestAmbientOcclusion(&cmd_list);
  TestNoiseFrame();
  TestReplacedHbao();
  context->ClearState();
  ssr::internal::runtime.objects = {};
  filter::internal::runtime.objects = {};
  ao::internal::runtime.objects = {};
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
