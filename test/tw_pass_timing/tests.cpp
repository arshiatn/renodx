// Time Each Pass (src/games/twattila/pass_timing.hpp) on the GPU, through ReShade API mocks (tw_sampler_lifetime's):
// its phases from the button to the file, with draws that only reach the add-on's event (no GPU work between the
// stamps).
// 1. A first run: one counting frame, the stamps made a chunk a present (commands x 1.25 + 1024, + 1), the timed frame,
//    the file with every command.
// 2. A second run: the stamps kept, the timed frame right after the counting frame.
// 3. A timed frame with more commands than stamps: more made and another frame timed, one file; meanwhile a present on
//    another device changes nothing.
// 4. A frame over MAX_COMMANDS: the first MAX_COMMANDS saved, said in the status; again the same (no endless retry).
// 5. CreateQuery failing part way (its vtable slot patched in this process): the frame timed with the stamps made, its
//    first commands saved; a second run the same.
// 6. Another device destroyed mid-run: nothing changes; the run's device destroyed: the run stops, stamps released, said
//    in the log.
// 8. A file that can't be written (a folder of its name there): said as a warning, no "saved to".
// The pass dump's parts that need no ReShade (pass_dump.hpp):
// 9. A "draws" frame's copy waiting for room goes on once the worker has finished a plain frame that filled the backlog.
// 10. done.txt that can't be written: the frame is FAILED in the log, not done.
// 11. ReadNow (x86's way): every mip of a 12 x 12 BC1 and an 8 x 8 x 4 BC3 texture, the last ones under a block's 4 texels,
//     to the byte.
// 12. Snapshot under a predicate that skips copies (CONTROL: a plain CopyResource under it copies nothing): the resource's
//     bytes; the predicate bound again after.
#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/pass_timing.hpp"
extern "C" __declspec(dllexport) const char* const NAME = "Pass timing test";
static std::mutex log_mutex;
static std::vector<std::string> log_lines;  // "<ReShade's level> <text>"
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  const std::lock_guard lock(log_mutex);
  log_lines.push_back(std::to_string(level) + " " + message);
}
#include "test/tw_sampler_lifetime/mock_reshade.hpp"

namespace timing = twattila::pass_timing;
namespace dump = twattila::pass_dump::internal;
using Microsoft::WRL::ComPtr;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::fflush(stdout); ExitProcess(1); } } while (false)

// The command list without tracked state: every shader hash 0.
struct Commands : mock::CommandList {
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
};

struct Rig {
  mock::Device device;
  Commands commands;
  mock::Queue queue;
};

static void Make(Rig* rig) {
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &rig->device.native,
                                    nullptr, &rig->commands.native)));
  rig->commands.owner = &rig->device;
  rig->queue.commands = &rig->commands;
}

// One frame: `draws` draw events, then the present.
static void Frame(Rig* rig, uint32_t draws) {
  for (uint32_t draw = 0; draw < draws; ++draw) timing::internal::OnDraw(&rig->commands, 3, 1, 0, 0);
  timing::OnPresent(&rig->queue, nullptr, nullptr, nullptr, 0, nullptr);
  rig->commands.native->Flush();
}

static timing::internal::Phase Phase() {
  const std::lock_guard lock(timing::internal::state.mutex);
  return timing::internal::state.phase;
}

static size_t Stamps() {
  const std::lock_guard lock(timing::internal::state.mutex);
  return timing::internal::state.stamps.size();
}

static std::string Status() {
  const std::lock_guard lock(timing::internal::state.mutex);
  return timing::internal::state.status;
}

// The log lines with `text` in them.
static size_t Logged(std::string_view text) {
  const std::lock_guard lock(log_mutex);
  return std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

static std::filesystem::path ExeFolder() {
  std::wstring exe(32768, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
  return std::filesystem::path(exe).parent_path();
}

// A run from the button: `counted` draws in the counting frame, `timed` in every other. Returns the presents it took.
static int Run(Rig* rig, uint32_t counted, uint32_t timed, const std::function<void(int)>& each_present = nullptr) {
  timing::Request();
  int presents = 0;
  while (Phase() != timing::internal::Phase::IDLE) {
    CHECK(presents < 2000);
    if (Phase() == timing::internal::Phase::READING) Sleep(1);
    Frame(rig, (Phase() == timing::internal::Phase::COUNTING ? counted : timed));
    ++presents;
    if (each_present) each_present(presents);
  }
  return presents;
}

// The saved file's command lines and its header's count.
static std::pair<size_t, size_t> FileCommands() {
  std::wstring exe(32768, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
  const auto path = std::filesystem::path(exe).parent_path() / "ia5_pass_timing_test_pass_timing.txt";
  std::ifstream file(path, std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  file.close();
  const std::string content = text.str();
  constexpr std::string_view HEADER = " ms from the first draw or dispatch to the present, ";
  size_t header = 0;
  if (const size_t at = content.find(HEADER); at != std::string::npos) header = std::stoul(content.substr(at + HEADER.size()));
  size_t lines = 0;
  if (size_t at = content.find("\n== Commands ==\n"); at != std::string::npos) {
    at = content.find('\n', at + 16);  // the column names
    for (; at != std::string::npos && at + 1 < content.size(); at = content.find('\n', at + 1)) ++lines;
  }
  std::filesystem::remove(path);
  return {lines, header};
}

// ID3D11Device::CreateQuery (vtable slot 24) letting `queries_left` timestamps through, then failing.
using CreateQueryFunction = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_QUERY_DESC*, ID3D11Query**);
static CreateQueryFunction real_create_query = nullptr;
static std::atomic<int> queries_left = 0;
static HRESULT STDMETHODCALLTYPE LimitedCreateQuery(ID3D11Device* device, const D3D11_QUERY_DESC* desc, ID3D11Query** query) {
  if (desc->Query == D3D11_QUERY_TIMESTAMP && queries_left.fetch_sub(1) <= 0) return E_OUTOFMEMORY;
  return real_create_query(device, desc, query);
}
static void SetCreateQuery(ID3D11Device* device, void* function) {
  void** vtable = *reinterpret_cast<void***>(device);
  DWORD protection = 0;
  CHECK(VirtualProtect(&vtable[24], sizeof(void*), PAGE_READWRITE, &protection));
  vtable[24] = function;
  CHECK(VirtualProtect(&vtable[24], sizeof(void*), protection, &protection));
}

static int Body();

// The mocks throw on a call they don't expect.
int main() {
  try {
    return Body();
  } catch (const std::exception& error) {
    std::printf("FAIL: %s\n", error.what());
    return 1;
  }
}

static int Body() {
  timing::internal::state.prefix = "ia5_pass_timing_test";
  Rig first;
  Rig second;
  Rig third;
  Make(&first);
  Make(&second);
  Make(&third);

  // 0. RENODX_TW_PASS_DUMP unset: pass_dump registers nothing (a register_event here would find no ReShade module).
  {
    CHECK(SetEnvironmentVariableW(L"RENODX_TW_PASS_DUMP", nullptr) || GetLastError() == ERROR_ENVVAR_NOT_FOUND);
    twattila::pass_dump::Install();
    std::printf("0 pass_dump without RENODX_TW_PASS_DUMP: enabled %d\n", static_cast<int>(twattila::pass_dump::internal::enabled.load()));
    CHECK(!twattila::pass_dump::internal::enabled.load() && !twattila::pass_dump::internal::recording.load());
  }
  // 1.
  {
    const int presents = Run(&first, 2500, 2500);
    std::printf("1 first run, 2500 commands: %d presents, %zu stamps, status \"%s\"\n", presents, Stamps(), Status().c_str());
    CHECK(Stamps() == 2500 + 625 + 1024 + 1);
    // The request, the count + 1000, 3 x 1000, the last 150 + the timed frame's start, its end, then the read (the
    // device may take a few presents).
    CHECK(presents >= 8 && presents < 8 + 100);
    CHECK(Status().starts_with("Saved: ") && Status().find(", 2500 commands, ") != std::string::npos);
    const auto [lines, header] = FileCommands();
    CHECK(lines == 2500 && header == 2500);
  }
  // 2.
  {
    const int presents = Run(&first, 2400, 2400);
    std::printf("2 second run, 2400 commands: %d presents, %zu stamps, status \"%s\"\n", presents, Stamps(), Status().c_str());
    CHECK(Stamps() == 4150 && presents >= 4 && presents < 4 + 100);  // the request, the count + the start, the end, the read
    const auto [lines, header] = FileCommands();
    CHECK(lines == 2400 && header == 2400);
  }
  // 3. Counted 100, timed 6000 (4149 stamped): stamps for 6000, another frame timed. The other device presents at each
  //    of the first run's presents while it prepares.
  {
    int other_presents = 0;
    const int presents = Run(&first, 100, 6000, [&](int) {
      if (Phase() != timing::internal::Phase::PREPARING) return;
      const size_t stamps = Stamps();
      Frame(&second, 50);
      ++other_presents;
      CHECK(Stamps() == stamps && Phase() == timing::internal::Phase::PREPARING);
    });
    std::printf("3 counted 100, timed 6000: %d presents, %zu stamps, %d presents of another device meanwhile, status \"%s\"\n",
                presents, Stamps(), other_presents, Status().c_str());
    CHECK(Stamps() == 6000 + 1500 + 1024 + 1 && other_presents > 0);
    CHECK(Status().find(", 6000 commands, ") != std::string::npos);
    const auto [lines, header] = FileCommands();
    CHECK(lines == 6000 && header == 6000);
  }
  // 4. 45000 commands, more than MAX_COMMANDS: the first 40000 saved, twice.
  for (int round = 0; round < 2; ++round) {
    const int presents = Run(&first, 45000, 45000);
    std::printf("4 over the cap (%d), 45000 commands: %d presents, %zu stamps, status \"%s\"\n", round, presents, Stamps(),
                Status().c_str());
    CHECK(Stamps() == timing::internal::MAX_COMMANDS + 1);
    CHECK(Status().find(", first 40000 of 45000 commands, ") != std::string::npos);
    const auto [lines, header] = FileCommands();
    CHECK(lines == 40000 && header == 40000);
  }
  // 5. The third device (its first run: the first device's stamps released): 2500 timestamps made, then none.
  {
    real_create_query = reinterpret_cast<CreateQueryFunction>((*reinterpret_cast<void***>(third.device.native.Get()))[24]);
    SetCreateQuery(third.device.native.Get(), reinterpret_cast<void*>(&LimitedCreateQuery));
    queries_left = 2500;
    for (int round = 0; round < 2; ++round) {
      const int presents = Run(&third, 3000, 3000);
      std::printf("5 CreateQuery failing after 2500 (%d), 3000 commands: %d presents, %zu stamps, status \"%s\"\n", round, presents,
                  Stamps(), Status().c_str());
      CHECK(Stamps() == 2500);
      CHECK(Status().find(", first 2499 of 3000 commands, ") != std::string::npos);
      const auto [lines, header] = FileCommands();
      CHECK(lines == 2499 && header == 2499);
    }
    SetCreateQuery(third.device.native.Get(), reinterpret_cast<void*>(real_create_query));
  }
  // 6. A run on the second device stopped by destroys while it prepares.
  {
    timing::Request();
    Frame(&second, 0);
    Frame(&second, 5000);
    CHECK(Phase() == timing::internal::Phase::PREPARING && Stamps() == 1000);
    timing::OnDestroyDevice(&third.device);
    CHECK(Phase() == timing::internal::Phase::PREPARING && Stamps() == 1000);
    timing::OnDestroyDevice(&second.device);
    std::printf("6 destroys mid-run: another device's left it preparing with 1000 stamps; its own: %zu stamps, status \"%s\"\n",
                Stamps(), Status().c_str());
    CHECK(Phase() == timing::internal::Phase::IDLE && Stamps() == 0);
    CHECK(Status() == "The game's device went away during the run: run it again.");
    CHECK(Logged("2 [Total War] Time Each Pass, no file saved: The game's device went away during the run") == 1);
    const int presents = Run(&second, 1000, 1000);
    CHECK(Status().find(", 1000 commands, ") != std::string::npos && presents >= 6 && presents < 6 + 100);
    const auto [lines, header] = FileCommands();
    CHECK(lines == 1000 && header == 1000);
    std::printf("6 a run after it: %d presents, status \"%s\"\n", presents, Status().c_str());
  }
  // 7. Own passes (OwnPass): 300 draws, each hosting two marks (one with a nested mark, which does nothing) and a native
  //    clear: counted 300 + 4 x 300; timed 300 x 5 commands, the Add-on passes sections with both passes x 300 and the
  //    300 hosts. A mark with no frame running or on a deferred context does nothing.
  {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    CHECK(SUCCEEDED(first.device.native->CreateTexture2D(&desc, nullptr, &texture)));
    CHECK(SUCCEEDED(first.device.native->CreateRenderTargetView(texture.Get(), nullptr, &rtv)));
    ComPtr<ID3D11DeviceContext> deferred;
    CHECK(SUCCEEDED(first.device.native->CreateDeferredContext(0, &deferred)));
    { const timing::OwnPass idle(first.commands.native.Get(), "idle", timing::Stage::PIXEL); }
    constexpr float CLEAR[4] = {};
    timing::Request();
    int presents = 0;
    uint32_t counted = 0;
    while (Phase() != timing::internal::Phase::IDLE) {
      CHECK(presents < 2000);
      if (Phase() == timing::internal::Phase::READING) Sleep(1);
      for (int draw = 0; draw < 300; ++draw) {
        timing::internal::OnDraw(&first.commands, 3, 1, 0, 0);
        {
          const timing::OwnPass mark(first.commands.native.Get(), "own_a", timing::Stage::COMPUTE);
          const timing::OwnPass nested(first.commands.native.Get(), "nested", timing::Stage::COMPUTE);
          const timing::OwnPass other_context(deferred.Get(), "deferred", timing::Stage::COMPUTE);
          first.commands.native->ClearRenderTargetView(rtv.Get(), CLEAR);
        }
        const timing::OwnPass mark(first.commands.native.Get(), "own_b", timing::Stage::COMPUTE);
      }
      if (Phase() == timing::internal::Phase::COUNTING) {
        const std::lock_guard lock(timing::internal::state.mutex);
        counted = timing::internal::state.counted;
      }
      timing::OnPresent(&first.queue, nullptr, nullptr, nullptr, 0, nullptr);
      first.commands.native->Flush();
      ++presents;
    }
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    std::ifstream file(std::filesystem::path(exe).parent_path() / "ia5_pass_timing_test_pass_timing.txt", std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    file.close();
    const std::string content = text.str();
    const auto section_lines = [&](std::string_view header) {
      size_t lines = 0;
      size_t at = content.find(header);
      if (at == std::string::npos) return SIZE_MAX;
      at = content.find('\n', content.find('\n', at + 1) + 1);  // past the column names
      for (; at != std::string::npos && at + 1 < content.size() && content[at + 1] != '\n'; at = content.find('\n', at + 1)) ++lines;
      return lines;
    };
    const size_t passes = section_lines("== Add-on passes: each own pass");
    const size_t hosts = section_lines("== Add-on passes: each host command without them ==");
    std::printf("7 own passes: counted %u, %d presents, %zu pass lines, %zu host lines, status \"%s\"\n", counted, presents, passes, hosts,
                Status().c_str());
    CHECK(counted == 300 + 4 * 300);
    CHECK(Status().find(", 1500 commands, ") != std::string::npos);
    CHECK(passes == 2 && hosts == 300);
    CHECK(content.find("\t300\town_a\tcs 00000000\n") != std::string::npos);
    CHECK(content.find("\t300\town_b\tcs 00000000\n") != std::string::npos);
    CHECK(content.find("nested") == std::string::npos && content.find("deferred") == std::string::npos);
    const auto [lines, header] = FileCommands();
    CHECK(lines == 1500 && header == 1500);
  }
  // 8.
  {
    const auto path = ExeFolder() / "ia5_pass_timing_test_pass_timing.txt";
    std::filesystem::create_directory(path);
    const size_t saved_before = Logged("saved to ");
    Run(&first, 100, 100);
    std::filesystem::remove(path);
    std::printf("8 a file that can't be written: status \"%s\"\n", Status().c_str());
    CHECK(Status().ends_with("ia5_pass_timing_test_pass_timing.txt could not be written."));
    CHECK(Logged("ia5_pass_timing_test_pass_timing.txt could not be written.") == 1 && Logged("saved to ") == saved_before);
  }
  const auto dumps = ExeFolder() / "pass_dump_rows";
  std::filesystem::remove_all(dumps);
  dump::state.root = dumps;
  dump::free_disk_bytes = [](const std::filesystem::path&) -> uint64_t { return uint64_t{1} << 50; };
  // 9.
  std::thread worker;
  {
    const auto draws = std::make_shared<dump::Frame>();
    draws->draws = true;
    draws->folder = dumps / "draws";
    draws->copies.push_back(std::make_unique<dump::Copy>());
    draws->copies[0]->staging_bytes = 1;
    const auto plain = std::make_shared<dump::Frame>();
    plain->present = 9;
    plain->folder = dumps / "plain";
    plain->bytes = 100;
    dump::state.in_flight_bytes = 1;
    dump::state.backlog_limit = 10;
    dump::state.queued_bytes = plain->bytes;
    std::atomic_bool room = false;
    std::thread render([&] {
      dump::Read(nullptr, {.frame = draws, .copy = draws->copies[0].get()});
      room = true;
    });
    Sleep(300);
    CHECK(!room);
    dump::state.queue.push_back({.frame = plain});  // no worker yet
    worker = std::thread(dump::Work);
    for (int waited = 0; waited < 5000 && !room; waited += 10) Sleep(10);
    std::printf("9 a copy waiting behind a plain frame: %s\n", room ? "goes on" : "WAITS FOR EVER");
    CHECK(room);
    render.join();
  }
  // 10.
  {
    const auto frame = std::make_shared<dump::Frame>();
    frame->present = 10;
    frame->folder = dumps / "no_done";
    std::filesystem::create_directories(frame->folder / "done.txt" / "in_the_way");
    {
      const std::lock_guard lock(dump::state.queue_mutex);
      dump::state.queued_bytes += frame->bytes;
      dump::state.queue.push_back({.frame = frame});
      dump::state.stopping = true;  // the worker ends once the queue is empty
    }
    dump::state.queue_wake.notify_one();
    worker.join();
    std::printf("10 done.txt: the plain frame's %s; one that can't be written: %zu FAILED, %zu done\n",
                std::filesystem::exists(dumps / "plain" / "done.txt") ? "there" : "MISSING", Logged("frame 10 FAILED (done.txt not written)"),
                Logged("frame 10 done"));
    CHECK(std::filesystem::exists(dumps / "plain" / "done.txt") && Logged("frame 9 done") == 1);
    CHECK(Logged("frame 10 FAILED (done.txt not written)") == 1 && Logged("frame 10 done") == 0 && dump::state.queued_bytes == 0);
  }
  std::filesystem::remove_all(dumps);
  dump::state.free_staging.clear();
  dump::state.free_staging_bytes = 0;
  // 11.
  {
    ID3D11Device* native = first.device.native.Get();
    ID3D11DeviceContext* context = first.commands.native.Get();
    const auto check = [&](const char* name, D3D11_RESOURCE_DIMENSION dimension, DXGI_FORMAT format, UINT side, UINT depth, UINT mips, UINT block_bytes) {
      std::vector<std::vector<uint8_t>> bytes(mips);
      std::vector<D3D11_SUBRESOURCE_DATA> data(mips);
      std::vector<dump::Subresource> subresources(mips);
      for (UINT mip = 0; mip < mips; ++mip) {
        const UINT mip_side = std::max(1u, side >> mip);
        const UINT blocks = (mip_side + 3) / 4;
        subresources[mip] = {.index = mip, .width = mip_side, .height = mip_side, .depth = std::max(1u, depth >> mip), .row_bytes = blocks * block_bytes, .rows = blocks};
        bytes[mip].resize(size_t{subresources[mip].row_bytes} * blocks * subresources[mip].depth);
        for (size_t at = 0; at < bytes[mip].size(); ++at) bytes[mip][at] = static_cast<uint8_t>((at * 37) + (mip * 101) + 1);
        data[mip] = {.pSysMem = bytes[mip].data(), .SysMemPitch = subresources[mip].row_bytes, .SysMemSlicePitch = subresources[mip].row_bytes * blocks};
      }
      ComPtr<ID3D11Resource> resource;
      if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE3D) {
        const D3D11_TEXTURE3D_DESC desc = {.Width = side, .Height = side, .Depth = depth, .MipLevels = mips, .Format = format, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        ComPtr<ID3D11Texture3D> texture;
        CHECK(SUCCEEDED(native->CreateTexture3D(&desc, data.data(), &texture)));
        resource = texture;
      } else {
        const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = mips, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        ComPtr<ID3D11Texture2D> texture;
        CHECK(SUCCEEDED(native->CreateTexture2D(&desc, data.data(), &texture)));
        resource = texture;
      }
      for (UINT mip = 0; mip < mips; ++mip) {
        const bool read = dump::ReadNow(context, resource.Get(), dimension, &subresources[mip], format, false);
        std::printf("11 %s mip %u (%u texels a side): %s\n", name, mip, subresources[mip].width,
                    (!read ? "NOT READ" : (subresources[mip].data == bytes[mip] ? "its bytes" : "OTHER BYTES")));
        CHECK(read && subresources[mip].data == bytes[mip]);
      }
    };
    check("BC1", D3D11_RESOURCE_DIMENSION_TEXTURE2D, DXGI_FORMAT_BC1_UNORM, 12, 1, 4, 8);
    check("BC3 volume", D3D11_RESOURCE_DIMENSION_TEXTURE3D, DXGI_FORMAT_BC3_UNORM, 8, 4, 4, 16);
  }
  // 12.
  {
    ID3D11Device* native = first.device.native.Get();
    ID3D11DeviceContext* context = first.commands.native.Get();
    std::array<uint8_t, 256> bytes = {};
    bytes.fill(0x5A);
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    ComPtr<ID3D11Buffer> buffer;
    CHECK(SUCCEEDED(native->CreateBuffer(&desc, &data, &buffer)));
    const std::array<uint8_t, 256> zeros = {};
    const D3D11_SUBRESOURCE_DATA zero_data = {.pSysMem = zeros.data()};
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> control;
    CHECK(SUCCEEDED(native->CreateBuffer(&staging_desc, &zero_data, &control)));
    // No sample drawn: the predicate is FALSE, and what is called under it with FALSE is skipped.
    const D3D11_QUERY_DESC predicate_desc = {.Query = D3D11_QUERY_OCCLUSION_PREDICATE};
    ComPtr<ID3D11Predicate> predicate;
    CHECK(SUCCEEDED(native->CreatePredicate(&predicate_desc, &predicate)));
    context->Begin(predicate.Get());
    context->End(predicate.Get());
    context->SetPredication(predicate.Get(), FALSE);
    context->CopyResource(control.Get(), buffer.Get());
    const auto frame = std::make_shared<dump::Frame>();
    dump::state.frame = frame;
    const size_t copy = dump::Snapshot(context, buffer.Get());
    ComPtr<ID3D11Predicate> bound;
    BOOL value = TRUE;
    context->GetPredication(&bound, &value);
    context->SetPredication(nullptr, FALSE);
    if constexpr (sizeof(void*) == 8) {
      CHECK(dump::state.in_flight.size() == 1);
      CHECK(dump::Read(context, dump::state.in_flight.front()));
      dump::state.in_flight.clear();
    }
    dump::state.frame.reset();
    dump::state.captured.clear();
    dump::state.free_staging.clear();
    dump::state.free_staging_bytes = 0;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    CHECK(SUCCEEDED(context->Map(control.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const bool control_skipped = std::memcmp(mapped.pData, zeros.data(), zeros.size()) == 0;
    context->Unmap(control.Get(), 0);
    const auto& copied = frame->copies[copy]->subresources[0].data;
    const bool same = std::ranges::equal(copied, bytes);
    std::printf("12 under a predicate that skips: CONTROL's copy %s, the dump's %s, the predicate %s\n", control_skipped ? "skipped" : "MADE",
                same ? "made" : "SKIPPED", (bound == predicate && value == FALSE) ? "bound again" : "LOST");
    CHECK(control_skipped && same && bound == predicate && value == FALSE);
  }
  timing::OnDestroyDevice(nullptr);
  std::printf("PASS\n");
  return 0;
}
