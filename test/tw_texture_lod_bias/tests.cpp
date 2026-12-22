// Texture LOD Bias on the GPU (texture_lod_bias.hpp): which of D3D11's sample instructions follow a sampler's MipLODBias
// (Warhammer III's G-buffer shaders: sample, sample_l, sample_b, sample_d), and which of the game's samplers the addon's
// clones replace in the main view (anisotropic always, wrapping trilinear with SetWrappingTrilinear, others never);
// part 3: the push_descriptors gate on 1,920 cases against the oracle; part 4 (R-2372 M6): the clones kept per slot.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_cpu_clock.hpp"
#include "../tw_device.hpp"
#include "test/no_dialogs.hpp"
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
#include "test/tw_sampler_lifetime/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;

void Check(bool good, const char* what) {
  if (!good) {
    printf("FAIL: %s\n", what);
    fflush(stdout);
    ExitProcess(1);
  }
}

ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, strlen(source), nullptr, nullptr, nullptr, "main", target, 0, 0, &code, &errors))) {
    printf("FAIL: compile %s: %s\n", target, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    ExitProcess(1);
  }
  return code;
}

// A device that can refuse to make samplers.
struct RefusingDevice : mock::Device {
  bool refuse = false;
  bool create_sampler(const reshade::api::sampler_desc& desc, reshade::api::sampler* out_sampler) override {
    return !refuse && mock::Device::create_sampler(desc, out_sampler);
  }
};

int main(int argc, char** argv) {
  namespace lod = twattila::texture_lod_bias;
  // Never a dialog (test/no_dialogs.hpp), and part 3's faulting pushes (a wrong gate's writes past the 16 slots) end as
  // a counted case or end the process (Debug's std::array check raises a structured exception that the push's __except
  // takes, or fails fast).
  _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {
    RaiseException(EXCEPTION_ARRAY_BOUNDS_EXCEEDED, 0, 0, nullptr);
  });
  RefusingDevice device;
  mock::CommandList commands;
  commands.owner = &device;
  const bool cpu_alone = argc > 1 && std::strcmp(argv[1], "cpu") == 0;
  Check(SUCCEEDED(cpu_alone ? tw_test::CreateNullDevice(&device.native, &commands.native)
                            : D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device.native, nullptr, &commands.native)),
        "device");
  mock::Queue queue;
  queue.commands = &commands;
  ID3D11Device* native = device.native.Get();
  ID3D11DeviceContext* context = commands.native.Get();

  // 3. T-F1 (d_r1592_1209 R-1593 F1): OnPushDescriptors' gate on every case of the table against the oracle, the gate's
  // condition at the change's parent (copied below). Slots are tracking in every case and tracking_devices is set
  // directly (SetTracking cannot make a tracking Slots with tracking_devices 0). Each case gets fresh Slots between guard
  // words: the body reached means bound / game changed; a write past the 16 slots changes the guards or the Slots'
  // other fields, or faults. A fault, or a snapshot other than the oracle's, is a differing case. Bias 0: no BindSlots.
  // Run alone with the argument "gate" (run.ps1's base and mutant arms); the exit code is 1 if a case differs.
  const auto gate_table = [&] {
    namespace api = reshade::api;
    constexpr uint64_t GUARD = 0xA5A5'5A5A'A5A5'5A5Aull;
    struct Guarded {
      std::array<uint64_t, 64> front;
      lod::internal::Slots slots;
      std::array<uint64_t, 64> back;
    };
    ComPtr<ID3D11SamplerState> pushed;
    const D3D11_SAMPLER_DESC pushed_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                            .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    Check(SUCCEEDED(native->CreateSamplerState(&pushed_desc, &pushed)), "the pushed sampler");
    ID3D11SamplerState* pushed_sampler = pushed.Get();
    std::array<api::sampler, 17> descriptors = {};
    descriptors.fill({reinterpret_cast<uintptr_t>(pushed_sampler)});
    // __try needs a function without C++ objects to unwind: the gate's call alone. false = the push faulted.
    const auto push = [&commands](api::shader_stage stages, const api::descriptor_table_update& update) {
      __try {
        lod::OnPushDescriptors(&commands, stages, {0}, 0, update);
      } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
      }
      return true;
    };
    uint32_t cases = 0;
    uint32_t differ = 0;
    uint32_t faulted = 0;
    for (const uint32_t tracking : {0u, 1u}) {
      for (const auto stages : {api::shader_stage::pixel, api::shader_stage::vertex, api::shader_stage::compute, api::shader_stage::all_graphics}) {
        for (const auto type : {api::descriptor_type::sampler, api::descriptor_type::shader_resource_view, api::descriptor_type::constant_buffer,
                                api::descriptor_type::sampler_with_resource_view}) {
          for (const uint32_t count : {0u, 1u, 15u, 16u, 17u}) {
            for (const uint32_t binding : {0u, 1u, 15u, 16u, 17u, 0xFFFFFFFFu}) {
              for (const bool addon : {false, true}) {
                // Never freed: a faulted push leaves its Slots' mutex held and its references taken.
                auto* raw = static_cast<std::byte*>(::operator new(sizeof(Guarded)));
                std::memset(raw, 0, sizeof(Guarded));
                auto* guarded = new (raw) Guarded;
                guarded->front.fill(GUARD);
                guarded->back.fill(GUARD);
                guarded->slots.tracking = true;
                for (uint32_t slot = 0; slot < lod::internal::SLOTS; ++slot) {
                  guarded->slots.bound[slot] = 0xB0B0'0000u + slot;
                }
                std::vector<std::byte> expected(raw, raw + sizeof(Guarded));
                // The oracle: the gate's condition at the change's parent (8f7f30de9), tracking_devices first.
                const bool oracle_reached = !(tracking == 0u || stages != api::shader_stage::pixel || type != api::descriptor_type::sampler
                                              || count == 0 || binding >= lod::internal::SLOTS || count > lod::internal::SLOTS - binding || addon);
                if (oracle_reached) {
                  for (uint32_t index = 0; index < count; ++index) {
                    const uint64_t handle = descriptors[index].handle;
                    std::memcpy(expected.data() + (reinterpret_cast<std::byte*>(&guarded->slots.bound[binding + index]) - raw), &handle, sizeof(handle));
                    std::memcpy(expected.data() + (reinterpret_cast<std::byte*>(std::addressof(guarded->slots.game[binding + index])) - raw), &pushed_sampler, sizeof(pushed_sampler));
                  }
                }
                lod::internal::device_slots.erase(&device);
                lod::internal::device_slots.emplace(&device, std::shared_ptr<lod::internal::Slots>(std::shared_ptr<void>(), &guarded->slots));
                lod::internal::tracking_devices.store(tracking);
                lod::internal::addon_sampler = addon;
                const bool completed = push(stages, {.binding = binding, .count = count, .type = type, .descriptors = descriptors.data()});
                lod::internal::addon_sampler = false;
                ++cases;
                const bool same = completed && std::memcmp(raw, expected.data(), sizeof(Guarded)) == 0;
                if (same) continue;
                ++differ;
                faulted += (completed ? 0u : 1u);
                if (differ <= 12) {
                  printf("  differs: tracking_devices %u, stages 0x%x, type %u, count %u, binding 0x%x, addon_sampler %d, oracle %s, %s\n", tracking,
                         static_cast<uint32_t>(stages), static_cast<uint32_t>(type), count, binding, addon ? 1 : 0, oracle_reached ? "reached" : "returns",
                         completed ? "snapshot differs" : "faulted");
                }
              }
            }
          }
        }
      }
    }
    lod::internal::device_slots.erase(&device);
    lod::internal::tracking_devices.store(0u);
    printf("GATE cases %u differ %u faulted %u\n", cases, differ, faulted);
    fflush(stdout);
    return (cases == 1920u) ? differ : 0xFFFFFFFFu;  // 2 x 4 x 4 x 5 x 6 x 2 cases, else not the table
  };
  if (argc > 1 && std::strcmp(argv[1], "gate") == 0) return (gate_table() == 0u ? 0 : 1);

  // 4. R-2372 M6: a slot keeps its sampler's clone until something changes the answer. Every such thing in turn, after each the
  // bound samplers against the list of the game's samplers read anew (as before the kept clones): the game's own, or its clone at
  // this bias. Digest: what the bound ones are (their descriptions), equal to the parent header's (run.ps1 -Mutants -Base). Alone
  // with the argument "clones".
  const auto clones_kept = [&] {
    namespace api = reshade::api;
    uint32_t binds = 0;
    uint32_t wrong = 0;
    uint64_t digest = 14695981039346656037ull;
    std::vector<ComPtr<ID3D11SamplerState>> clones;  // held: an outdated one stays a sampler
    const auto make = [&device](api::filter_mode filter, api::texture_address_mode address, float mip_lod_bias) {
      api::sampler_desc desc = {};
      desc.filter = filter;
      desc.address_u = desc.address_v = desc.address_w = address;
      desc.mip_lod_bias = mip_lod_bias;
      api::sampler sampler = {};
      Check(device.create_sampler(desc, &sampler), "a sampler of the game's");
      return sampler;
    };
    const auto anisotropic = make(api::filter_mode::anisotropic, api::texture_address_mode::wrap, 0.f);
    const auto other_anisotropic = make(api::filter_mode::anisotropic, api::texture_address_mode::wrap, 0.5f);
    const auto trilinear = make(api::filter_mode::min_mag_mip_linear, api::texture_address_mode::wrap, 0.f);
    const auto point = make(api::filter_mode::min_mag_mip_point, api::texture_address_mode::wrap, 0.f);
    const auto reused = make(api::filter_mode::min_mag_mip_point, api::texture_address_mode::clamp, 0.f);
    bool trilinear_biased = false;
    // The game's PSSetSamplers and ReShade's event, then each slot's sampler against its answer now.
    const auto bind = [&](const char* step, uint32_t first, std::vector<api::sampler> samplers) {
      std::array<ID3D11SamplerState*, lod::internal::SLOTS> natives = {};
      for (size_t index = 0; index < samplers.size(); ++index) natives[index] = reinterpret_cast<ID3D11SamplerState*>(samplers[index].handle);
      context->PSSetSamplers(first, static_cast<UINT>(samplers.size()), natives.data());
      lod::OnPushDescriptors(&commands, api::shader_stage::pixel, {0}, 0,
                             {.binding = first, .count = static_cast<uint32_t>(samplers.size()), .type = api::descriptor_type::sampler, .descriptors = samplers.data()});
      for (size_t index = 0; index < samplers.size(); ++index) {
        ++binds;
        ComPtr<ID3D11SamplerState> bound;
        context->PSGetSamplers(first + static_cast<UINT>(index), 1, &bound);
        uint64_t answer = samplers[index].handle;
        lod::internal::samplers.if_contains(answer, [&](const auto& entry) {
          if ((entry.second.trilinear && !trilinear_biased) || device.refuse) return;
          answer = (entry.second.clone_bias == lod::Bias() ? entry.second.clone.handle : 0u);
        });
        const bool good = reinterpret_cast<uint64_t>(bound.Get()) == answer;
        if (!good) {
          ++wrong;
          printf("  wrong after: %s (slot %zu)\n", step, first + index);
        }
        D3D11_SAMPLER_DESC desc = {};
        if (bound) {
          bound->GetDesc(&desc);
          clones.push_back(bound);
        }
        for (const uint32_t value : {static_cast<uint32_t>(desc.Filter), static_cast<uint32_t>(desc.AddressU), std::bit_cast<uint32_t>(desc.MipLODBias)}) {
          digest = (digest ^ value) * 1099511628211ull;
        }
      }
    };
    lod::SetMainView([] { return true; });
    lod::SetBias(-2.f);
    // Another device tracked first: its context's events take the look-up.
    mock::Device other_device;
    mock::CommandList other_commands;
    other_commands.owner = &other_device;
    Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &other_device.native, nullptr, &other_commands.native)),
          "another device");
    mock::Queue other_queue;
    other_queue.commands = &other_commands;
    lod::SetTracking(&other_queue, true);
    lod::SetTracking(&queue, true);
    bind("the first binds", 0, {anisotropic, trilinear, point});
    bind("the same again", 0, {anisotropic, trilinear, point});
    bind("the same in another slot", 5, {anisotropic});
    lod::SetBias(-1.f);
    bind("another bias", 0, {anisotropic});
    lod::SetBias(-2.f);
    bind("the first bias again, its clone replaced meanwhile", 5, {anisotropic});
    lod::SetWrappingTrilinear(trilinear_biased = true);
    bind("Trilinear Samplers on", 1, {trilinear});
    const std::string report = lod::Report();
    lod::SetWrappingTrilinear(trilinear_biased = false);
    bind("Trilinear Samplers off", 1, {trilinear});
    bind("another sampler in the slot", 1, {other_anisotropic});
    // A destroyed sampler's address taken by one of another kind: first by one the bias takes, then by one it does not.
    api::sampler_desc desc = {};
    desc.address_u = desc.address_v = desc.address_w = api::texture_address_mode::clamp;
    bind("a point sampler", 3, {reused});
    bind("none", 3, {{0}});
    lod::OnDestroySampler(&device, reused);
    desc.filter = api::filter_mode::anisotropic;
    lod::OnInitSampler(&device, desc, reused);
    bind("an anisotropic one at its address", 3, {reused});
    bind("none", 3, {{0}});
    lod::OnDestroySampler(&device, reused);
    desc.filter = api::filter_mode::min_mag_mip_point;
    lod::OnInitSampler(&device, desc, reused);
    bind("a point one at its address", 3, {reused});
    // A clone refused, then made.
    lod::SetBias(-3.f);
    device.refuse = true;
    bind("a clone refused", 0, {anisotropic});
    device.refuse = false;
    bind("the same, made", 0, {anisotropic});
    // Another context's bind, and one on a destroyed device's list (its Slots held here): neither touches this device's slots.
    const auto slots = lod::internal::SlotsFor(&device);
    const auto elsewhere = [&](const char* step, mock::CommandList* list) {
      ++binds;
      lod::OnPushDescriptors(list, api::shader_stage::pixel, {0}, 0, {.binding = 7, .count = 1, .type = api::descriptor_type::sampler, .descriptors = &point});
      if (!slots->game[7]) return;
      ++wrong;
      slots->game[7].Reset();
      printf("  wrong after: %s\n", step);
    };
    lod::SetMainView([] { return false; });
    elsewhere("another context's bind", &other_commands);
    if (lod::internal::SlotsFor(&other_device)->game[7].Get() != reinterpret_cast<ID3D11SamplerState*>(point.handle)) {
      ++wrong;
      puts("  wrong after: another context's bind (its own slot not recorded)");
    }
    context->ClearState();
    lod::OnDestroyDevice(&device);
    elsewhere("a bind after the device's end", &commands);
    slots->game = {};
    lod::SetTracking(&other_queue, false);
    lod::Shutdown();
    for (const auto sampler : {anisotropic, other_anisotropic, trilinear, point, reused}) device.destroy_sampler(sampler);
    printf("CLONES %s\nCLONES binds %u wrong %u digest 0x%016llX\n", report.c_str(), binds, wrong, static_cast<unsigned long long>(digest));
    fflush(stdout);
    return wrong;
  };
  if (argc > 1 && std::strcmp(argv[1], "clones") == 0) return (clones_kept() == 0u ? 0 : 1);
  // "cpu" (R-2372 M6; a number, no bar): an event of the game's PSSetSamplers in the main view, one slot, two samplers in turn, 40 of
  // the game's known.
  if (cpu_alone) {
    std::array<reshade::api::sampler, 40> game = {};
    for (size_t index = 0; index < game.size(); ++index) {
      reshade::api::sampler_desc desc = {};
      desc.filter = reshade::api::filter_mode::anisotropic;
      desc.mip_lod_bias = 0.01f * static_cast<float>(index);
      Check(device.create_sampler(desc, &game[index]), "a sampler of the game's");
    }
    lod::SetMainView([] { return true; });
    lod::SetBias(-1.f);
    lod::SetTracking(&queue, true);
    const double ticks = tw_test::StartCpuClock();
    constexpr size_t EVENTS = 2000;
    std::vector<double> times;
    for (int repeat = 0; repeat < 1000; ++repeat) {
      uint64_t spent = 0;
      for (size_t event = 0; event < EVENTS; ++event) {
        const auto slot = static_cast<uint32_t>(event % 4);
        const auto& sampler = game[(slot * 2) + (event / 64 % 2)];
        auto* native_sampler = reinterpret_cast<ID3D11SamplerState*>(sampler.handle);
        context->PSSetSamplers(slot, 1, &native_sampler);
        const uint64_t start = __rdtsc();
        lod::OnPushDescriptors(&commands, reshade::api::shader_stage::pixel, {0}, 0,
                               {.binding = slot, .count = 1, .type = reshade::api::descriptor_type::sampler, .descriptors = &sampler});
        spent += __rdtsc() - start;
      }
      context->Flush();
      if (repeat >= 100) times.push_back(static_cast<double>(spent) / ticks * 1e6 / EVENTS);
    }
    const auto found = tw_test::Times(times);
    printf("CPU (not a gate) a PSSetSamplers event in the main view: %.1f ns median, %.1f least of %zu\n", found.median, found.least, times.size());
    fflush(stdout);
    return 0;
  }

  // A 4K target (R-631) and a 4K texture whose mip m holds m everywhere, drawn REPEAT times over the target (uv x REPEAT):
  // 8 texels a pixel each way, level 3, the 64 x 64 texture's ratio to its old 8 x 8 target. (A texture 8 times the
  // target, 30720 wide, is past D3D11's 16384 limit.)
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr UINT REPEAT = 8;
  constexpr UINT MIPS = 12;  // the full chain down to 1 x 1
  std::vector<std::vector<float>> levels;
  std::vector<D3D11_SUBRESOURCE_DATA> initial;
  for (UINT mip = 0; mip < MIPS; ++mip) {
    levels.emplace_back(size_t{std::max(WIDTH >> mip, 1u)} * std::max(HEIGHT >> mip, 1u), static_cast<float>(mip));
  }
  for (UINT mip = 0; mip < MIPS; ++mip) {
    initial.push_back({.pSysMem = levels[mip].data(), .SysMemPitch = std::max(WIDTH >> mip, 1u) * 4});
  }
  const D3D11_TEXTURE2D_DESC texture_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = MIPS, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                             .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> texture_srv;
  Check(SUCCEEDED(native->CreateTexture2D(&texture_desc, initial.data(), &texture)), "texture");
  Check(SUCCEEDED(native->CreateShaderResourceView(texture.Get(), nullptr, &texture_srv)), "texture view");
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                            .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_rtv;
  Check(SUCCEEDED(native->CreateTexture2D(&target_desc, nullptr, &target)), "target");
  Check(SUCCEEDED(native->CreateRenderTargetView(target.Get(), nullptr, &target_rtv)), "target view");
  D3D11_TEXTURE2D_DESC staging_desc = target_desc;
  staging_desc.BindFlags = 0;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Check(SUCCEEDED(native->CreateTexture2D(&staging_desc, nullptr, &staging)), "staging");

  const std::string vertex_source = "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0) {"
                                    "  uv = float2((id << 1) & 2, id & 2); position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); uv *= "
                                    + std::to_string(REPEAT) + "; }";
  const auto vertex_code = Compile(vertex_source.c_str(), "vs_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  Check(SUCCEEDED(native->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex_shader)), "vertex shader");
  struct Op {
    const char* name;
    const char* body;
    ComPtr<ID3D11PixelShader> shader;
  };
  std::array<Op, 4> ops = {{{"sample", "t.Sample(s, uv)"},
                            {"sample_l (level 3)", "t.SampleLevel(s, uv, 3)"},
                            {"sample_b (bias 0)", "t.SampleBias(s, uv, 0)"},
                            {"sample_d", "t.SampleGrad(s, uv, ddx(uv), ddy(uv))"}}};
  for (auto& op : ops) {
    const std::string source = std::string("Texture2D<float> t : register(t0); SamplerState s : register(s0);"
                                           "float main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return ")
                               + op.body + "; }";
    const auto code = Compile(source.c_str(), "ps_5_0");
    Check(SUCCEEDED(native->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &op.shader)), "pixel shader");
  }
  // The level the sampler bound at s0 gives an op (no sampler bound here: the slot as it is).
  const auto level = [&](ID3D11PixelShader* shader) {
    const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0.f, 1.f};
    context->OMSetRenderTargets(1, target_rtv.GetAddressOf(), nullptr);
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetInputLayout(nullptr);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetShaderResources(0, 1, texture_srv.GetAddressOf());
    context->Draw(3, 0);
    context->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
    const float value = static_cast<const float*>(mapped.pData)[(HEIGHT / 2) * (mapped.RowPitch / 4) + WIDTH / 2];
    context->Unmap(staging.Get(), 0);
    return value;
  };

  // 1. D3D11 itself: each op with the game's two filters, the sampler's MipLODBias 0 and -2.
  struct Native {
    const char* name;
    D3D11_FILTER filter;
  };
  for (const Native& filter : {Native{"anisotropic", D3D11_FILTER_ANISOTROPIC}, Native{"trilinear", D3D11_FILTER_MIN_MAG_MIP_LINEAR}}) {
    for (const auto& op : ops) {
      std::array<float, 2> got = {};
      for (const int biased : {0, 1}) {
        const D3D11_SAMPLER_DESC desc = {.Filter = filter.filter, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                         .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MipLODBias = biased ? -2.f : 0.f, .MaxAnisotropy = 16,
                                         .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
        ComPtr<ID3D11SamplerState> sampler;
        Check(SUCCEEDED(native->CreateSamplerState(&desc, &sampler)), "native sampler");
        context->PSSetSamplers(0, 1, sampler.GetAddressOf());
        got[biased] = level(op.shader.Get());
      }
      printf("%-11s %-20s level %.2f, with MipLODBias -2: %.2f\n", filter.name, op.name, got[0], got[1]);
      Check(std::abs(got[0] - 3.f) < 0.01f, "the op's own level is 3");
      // The spec: the sampler's bias joins the computed level (sample, sample_b, sample_d) and the given one (sample_l).
      Check(std::abs(got[1] - 1.f) < 0.01f, "MipLODBias -2 gives level 1");
    }
  }

  // 2. The addon: the game's samplers bound through ReShade's events in the main view at a bias of -2.
  const auto make = [&](reshade::api::filter_mode filter, reshade::api::texture_address_mode address) {
    reshade::api::sampler_desc desc = {};
    desc.filter = filter;
    desc.address_u = desc.address_v = desc.address_w = address;
    desc.max_anisotropy = 16.f;
    reshade::api::sampler sampler = {};
    Check(device.create_sampler(desc, &sampler), "the game's sampler");
    return sampler;
  };
  using reshade::api::filter_mode;
  using reshade::api::texture_address_mode;
  const auto anisotropic = make(filter_mode::anisotropic, texture_address_mode::wrap);
  const auto trilinear_wrap = make(filter_mode::min_mag_mip_linear, texture_address_mode::wrap);
  const auto trilinear_clamp = make(filter_mode::min_mag_mip_linear, texture_address_mode::clamp);
  const auto point_wrap = make(filter_mode::min_mag_mip_point, texture_address_mode::wrap);
  lod::SetMainView([] { return true; });
  lod::SetBias(-2.f);
  lod::SetTracking(&queue, true);
  // The game's PSSetSamplers, then ReShade's push_descriptors; the level the bound sampler gives sample.
  const auto drawn_with = [&](reshade::api::sampler sampler) {
    auto* game = reinterpret_cast<ID3D11SamplerState*>(sampler.handle);
    context->PSSetSamplers(0, 1, &game);
    lod::OnPushDescriptors(&commands, reshade::api::shader_stage::pixel, {0}, 0,
                           {.binding = 0, .count = 1, .type = reshade::api::descriptor_type::sampler, .descriptors = &sampler});
    return level(ops[0].shader.Get());
  };
  Check(std::abs(drawn_with(anisotropic) - 1.f) < 0.01f, "an anisotropic sampler is biased");
  Check(std::abs(drawn_with(trilinear_wrap) - 3.f) < 0.01f, "a wrapping trilinear sampler stays the game's by default");
  lod::SetWrappingTrilinear(true);
  Check(std::abs(drawn_with(trilinear_wrap) - 1.f) < 0.01f, "with SetWrappingTrilinear a wrapping trilinear sampler is biased");
  Check(std::abs(drawn_with(trilinear_clamp) - 3.f) < 0.01f, "a clamping trilinear sampler (post passes) never");
  Check(std::abs(drawn_with(point_wrap) - 3.f) < 0.01f, "a point sampler never");
  const std::string report = lod::Report();
  printf("%s\n", report.c_str());
  Check(report.find("1 anisotropic, 1 trilinear wrapping (biased), 2 others; 2 of them with a biased copy now") != std::string::npos,
        "Log Details' line counts the samplers");
  lod::SetWrappingTrilinear(false);
  Check(std::abs(drawn_with(trilinear_wrap) - 3.f) < 0.01f, "SetWrappingTrilinear off: the game's sampler again");
  lod::SetMainView([] { return false; });
  lod::OnBindViewports(&commands, 0, 0, nullptr);
  Check(std::abs(drawn_with(anisotropic) - 3.f) < 0.01f, "outside the main view the game's sampler");
  lod::SetTracking(&queue, false);
  for (const auto sampler : {anisotropic, trilinear_wrap, trilinear_clamp, point_wrap}) device.destroy_sampler(sampler);
  context->ClearState();
  lod::Shutdown();
  Check(lod::SamplerCount() == 0, "shutdown clears the samplers");
  Check(gate_table() == 0u, "the push_descriptors gate equals the oracle on all 1,920 cases");
  Check(clones_kept() == 0u, "a slot's kept clone is what its sampler's look-up gives");
  puts("PASS: MipLODBias moves sample, sample_l, sample_b and sample_d alike (anisotropic and trilinear); the clones replace anisotropic samplers, wrapping trilinear ones only with SetWrappingTrilinear, clamping and point ones never; Log Details' counts; the push_descriptors gate equals the oracle on 1,920 cases");
}
