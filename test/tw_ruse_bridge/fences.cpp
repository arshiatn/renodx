// R.U.S.E.'s Anti-Aliasing GPU Sync (src/games/ruse/bridge.hpp HandToProxy and HandToHost over utils/gpu_fence.hpp) on the GPU, no
// helper, a device with the game's own flags. Bars written before the first run.
// 16a. HandToProxy gives D3D9's work to the card before its signal, and waits for nothing on the CPU: one flush of an event query,
//    then one signal on the device's own context, in this order.
// 16b. HandToHost's signal comes without another D3D11 call (the D3D9 queue waits for it, and the present for that queue).
// 16c. 300 frames without a CPU wait between them: D3D9 writes the frame's number behind 1,000 fills, D3D11 reads it after
//    HandToProxy and writes it back behind 100 clears, D3D9 reads it after HandToHost: always this frame's, both ways.
// 16d. A fence that isn't the device's (gpu_fence throws): no exception leaves, GPU Sync is off with one line, the CPU waits.
// 16e. A signal that is refused, not thrown (the device's binding gone: gpu_fence logs it and gives no value): GPU Sync is off with one
//    line at the first hand-over, and the next ones log nothing more.
// Fault (run.ps1 -Fences -Fault): refused (HandToProxy goes on asking: 16e red).
// The forms without the flush are not run (a queue that waits for a signal nobody sends hangs the card): 16a's judge gets their
// order as text. A run that hangs all the same ends itself after two minutes.
#include "test/tw_ruse_bridge/scene.hpp"

#include <atomic>
#include <thread>

extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
extern "C" __declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}

namespace fence = renodx::utils::gpu_fence;

namespace {

// What HandToProxy did, in order: s a query's flush, w a look at a query without one or after the first, k the signal.
std::string events;
const DWORD own_thread = GetCurrentThreadId();  // the driver may signal from a thread of its own
D3DKMT_HANDLE host_context = 0;

using GetDataFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DQuery9*, void*, DWORD, DWORD);
GetDataFn original_get_data = nullptr;
HRESULT STDMETHODCALLTYPE GetData(IDirect3DQuery9* query, void* data, DWORD size, DWORD flags) {
  if (GetCurrentThreadId() == own_thread) {
    events += ((flags & D3DGETDATA_FLUSH) != 0 && events.empty() ? 's' : 'w');
  }
  return original_get_data(query, data, size, flags);
}

decltype(&D3DKMTSignalSynchronizationObjectFromGpu2) original_signal = nullptr;
NTSTATUS APIENTRY Signal(const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2* arguments) {
  // The D3D11 runtime may come through here too, for its own context.
  if (GetCurrentThreadId() == own_thread && arguments->BroadcastContextCount == 1 && arguments->BroadcastContextArray[0] == host_context) {
    events += 'k';
  }
  return original_signal(arguments);
}

bool SubmitsThenSignals(std::string_view order) { return order == "sk"; }

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::thread([] {
    Sleep(120000);
    std::printf("FAIL: still running after two minutes (a queue waits for a signal that doesn't come)\n");
    TerminateProcess(GetCurrentProcess(), 3);
  }).detach();
  Devices devices = MakeDevices(D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE | D3DCREATE_FPU_PRESERVE);
  auto* host = devices.host.Get();
  auto* context = devices.context.Get();
  auto& state = bridge::state;
  state.width = 256;
  state.height = 144;
  REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_A16B16G16R16F, &state.color));
  REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_A16B16G16R16F, &state.output));

  // As the add-on attaches it (addon.cpp), its device told by ReShade's init_device.
  REQUIRE(fence::Use(DLL_PROCESS_ATTACH));
  REQUIRE(fence::internal::TrackDevice(host));
  ComPtr<IUnknown> identity;
  REQUIRE(SUCCEEDED(host->QueryInterface(IID_PPV_ARGS(identity.GetAddressOf()))));
  fence::internal::native_device_contexts.if_contains(identity.Get(), [](const auto& entry) {
    const auto& [device, binding] = entry;
    host_context = binding.CONTEXT.context;
  });
  REQUIRE(host_context != 0);
  state.host_fence = std::make_unique<fence::Fence>(host);
  state.proxy_fence = std::make_unique<fence::Fence>(devices.proxy.Get());

  {
    ComPtr<IDirect3DQuery9> query;
    REQUIRE(SUCCEEDED(host->CreateQuery(D3DQUERYTYPE_EVENT, query.GetAddressOf())));
    constexpr size_t GET_DATA = 7;
    const auto get_data = reinterpret_cast<GetDataFn>((*reinterpret_cast<void***>(query.Get()))[GET_DATA]);
    const auto signal = reinterpret_cast<decltype(original_signal)>(
        GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTSignalSynchronizationObjectFromGpu2"));
    for (const auto& function : {renodx::utils::minhook::Function(get_data, &GetData, &original_get_data),
                                 renodx::utils::minhook::Function(signal, &Signal, &original_signal)}) {
      renodx::utils::minhook::Create(function);
      renodx::utils::minhook::Enable(function);
    }
  }

  const ComPtr<IDirect3DTexture9> heavy = MakeTarget(host, D3DFMT_A16B16G16R16F);
  REQUIRE(heavy != nullptr);
  const ComPtr<IDirect3DSurface9> heavy_surface = Level(heavy.Get());
  constexpr UINT FRAMES = 300;
  D3D11_TEXTURE2D_DESC ring_desc = {.Width = FRAMES, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                    .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> proxy_read;
  REQUIRE(SUCCEEDED(devices.proxy->CreateTexture2D(&ring_desc, nullptr, proxy_read.GetAddressOf())));
  ComPtr<IDirect3DTexture9> host_read;
  REQUIRE(SUCCEEDED(host->CreateTexture(FRAMES, 1, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, host_read.GetAddressOf(), nullptr)));
  const ComPtr<IDirect3DSurface9> host_read_surface = Level(host_read.Get());
  ring_desc = {.Width = 2048, .Height = 2048, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> proxy_heavy;
  ComPtr<ID3D11RenderTargetView> proxy_heavy_view;
  ComPtr<ID3D11RenderTargetView> output_view;
  REQUIRE(SUCCEEDED(devices.proxy->CreateTexture2D(&ring_desc, nullptr, proxy_heavy.GetAddressOf())));
  REQUIRE(SUCCEEDED(devices.proxy->CreateRenderTargetView(proxy_heavy.Get(), nullptr, proxy_heavy_view.GetAddressOf())));
  REQUIRE(SUCCEEDED(devices.proxy->CreateRenderTargetView(state.output.proxy.Get(), nullptr, output_view.GetAddressOf())));

  // 16b first: nothing has waited on either queue yet.
  const uint64_t before = state.proxy_fence->GetCompletedValue();
  context->ClearRenderTargetView(output_view.Get(), std::array<float, 4>{}.data());
  bridge::HandToHost(devices.proxy.Get(), context, host);
  const auto started = std::chrono::steady_clock::now();
  double ms = 0;
  while (state.proxy_fence != nullptr && state.proxy_fence->GetCompletedValue() == before && ms < 2000) {
    Sleep(0);
    ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  }
  std::printf("16b: HandToHost's signal came after %.2f ms without another D3D11 call\n", ms);
  CHECK(state.proxy_fence != nullptr && ms < 2000);
  context->Flush();  // else what follows would hang

  // 16a and 16c.
  logged.clear();
  size_t wrong_order = 0;
  constexpr std::array<RECT, 2> FILLED = {{{0, 0, 1024, 1024}, {0, 0, 16, 16}}};
  for (UINT frame = 0; frame < FRAMES; ++frame) {
    host->BeginScene();
    for (int fill = 0; fill < 1000; ++fill) host->ColorFill(heavy_surface.Get(), &FILLED[fill < 200 ? 0 : 1], D3DCOLOR_ARGB(255, fill & 255, 0, 0));
    host->ColorFill(state.color.host_surface.Get(), nullptr, D3DCOLOR_ARGB(255, frame & 255, frame >> 8, 0));
    host->EndScene();
    events.clear();
    bridge::HandToProxy(host, context);
    if (!SubmitsThenSignals(events) && wrong_order++ == 0) {
      std::printf("  frame %u: HandToProxy did \"%s\", not \"sk\"\n", frame, events.c_str());
    }
    constexpr D3D11_BOX TEXEL = {.left = 100, .top = 70, .front = 0, .right = 101, .bottom = 71, .back = 1};
    context->CopySubresourceRegion(proxy_read.Get(), 0, frame, 0, 0, state.color.proxy.Get(), 0, &TEXEL);
    for (int clear = 0; clear < 100; ++clear) context->ClearRenderTargetView(proxy_heavy_view.Get(), std::array<float, 4>{0, 0, 0, 1}.data());
    context->ClearRenderTargetView(output_view.Get(), std::array<float, 4>{static_cast<float>(frame), 0, 0, 1}.data());
    bridge::HandToHost(devices.proxy.Get(), context, host);
    const RECT from = {100, 70, 101, 71};
    const RECT to = {static_cast<LONG>(frame), 0, static_cast<LONG>(frame) + 1, 1};
    REQUIRE(SUCCEEDED(host->StretchRect(state.output.host_surface.Get(), &from, host_read_surface.Get(), &to, D3DTEXF_NONE)));
    if (frame % 50 == 49) {
      bridge::WaitHost(host);  // as the present waits (Wait for Each Frame Copy)
    }
  }
  bridge::WaitHost(host);
  bridge::WaitProxy(devices.proxy.Get(), context);
  const std::vector<uint8_t> proxy_numbers = ReadProxy(devices, proxy_read.Get(), 8);
  const std::vector<uint8_t> host_numbers = ReadHost(host, host_read_surface.Get(), 8);
  std::array<size_t, 2> old = {};
  for (UINT frame = 0; frame < FRAMES; ++frame) {
    const size_t texel = size_t{frame} * 4;
    old[0] += (std::lround(Half(proxy_numbers, texel) * 255.f) + (std::lround(Half(proxy_numbers, texel + 1) * 255.f) * 256) != static_cast<long>(frame)) ? 1 : 0;
    old[1] += (std::lround(Half(host_numbers, texel)) != static_cast<long>(frame)) ? 1 : 0;
  }
  std::printf("16a: %u hand-overs to D3D11, %zu not a flush and then the signal\n", FRAMES, wrong_order);
  std::printf("16c: %u frames: D3D11 read another number %zu times, D3D9 %zu times; %zu log lines\n", FRAMES, old[0], old[1], logged.size());
  CHECK(wrong_order == 0);
  CHECK(old[0] == 0 && old[1] == 0);
  CHECK(logged.empty());  // gpu_fence names each signal or wait it refuses: no hidden CPU wait
  CHECK(state.host_fence != nullptr && state.proxy_fence != nullptr);
  // The forms before: the signal alone, the signal first, the CPU's wait.
  for (const std::string_view order : {"k", "ks", "sw", "skw", ""}) CHECK(!SubmitsThenSignals(order));

  // 16d.
  std::swap(state.host_fence, state.proxy_fence);
  bool left = false;
  try {
    bridge::HandToProxy(host, context);
    bridge::HandToHost(devices.proxy.Get(), context, host);
  } catch (const std::exception& error) {
    left = true;
    std::printf("  thrown: %s\n", error.what());
  }
  const auto stop_lines = [] {
    return std::ranges::count_if(logged, [](const std::string& line) { return line.find("GPU sync stopped") != std::string::npos; });
  };
  const auto stopped = stop_lines();
  std::printf("16d: with the other's fence: %s, %td lines say GPU sync stopped\n", (left ? "an exception leaves" : "no exception leaves"), stopped);
  CHECK(!left && stopped == 1 && state.host_fence == nullptr && state.proxy_fence == nullptr);

  // 16e. The fences made again, as Ready does after a Reset; then their device's binding goes: no work of theirs reaches the card.
  state.host_fence = std::make_unique<fence::Fence>(host);
  state.proxy_fence = std::make_unique<fence::Fence>(devices.proxy.Get());
  REQUIRE(fence::internal::UntrackDevice(host));
  logged.clear();
  std::array<size_t, 3> lines = {};
  for (size_t& count : lines) {
    bridge::HandToProxy(host, context);
    count = logged.size();
  }
  std::printf("16e: a refused signal at three hand-overs: %td lines say GPU sync stopped; %zu, %zu, %zu log lines after each\n", stop_lines(), lines[0],
              lines[1], lines[2]);
  CHECK(stop_lines() == 1 && lines[2] == lines[0] && state.host_fence == nullptr && state.proxy_fence == nullptr);

  std::printf("%s\n", failures == 0 ? "PASS" : (std::to_string(failures) + " FAILURES").c_str());
  // No teardown of the devices under the hooks.
  TerminateProcess(GetCurrentProcess(), failures == 0 ? 0 : 1);
}
