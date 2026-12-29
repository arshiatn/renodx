// The D3D11 pass speed round's replay (d3d11_pass_speed.md 3.3): a pass dump's frame (pass_dump.hpp's folder: manifest.json,
// blobs\, done.txt) replayed through the modules' own internal entry points, each event from its own dumped inputs, on
// the hardware GPU.
//   replay.exe --self-test <folder> [--race-map <csos>]   dumps its own frames (3840 x 2160) through
//              pass_dump into <folder>\self\, replays them, then its controls (each must fail); its runs of this exe
//              again (each event alone in a new process, --time, unknown names) and its doctored copies stay there
//   replay.exe --exact <frame> [--race-map <csos>] [--out <dir>] [--against <dir>] [--skip <event>[,<event>]]
//              [--only <event>[,<event>]]   (--only: these events alone, the others "not asked"; a name that
//              is no event's exits 2, one the frame lacks is printed)
//     --race-map <csos>: run.ps1's race-map csos, its race_map_s<N> or race_map_s<N>_all folder (N: this build's
//     BEND_SSS_RACE_SLOTS; _all: compiled with BEND_SSS_ALL_WRITES, every thread writes its pixel, run.ps1's choice; any
//     other folder is refused: another slot count's csos would write past this build's buffers)
//     Each replayed event ends with one "verdict" line: PASS, or FAIL and the rules it broke (the dump's afters, the
//     callback's checks, --against, the second replay, the race-map build).
//   replay.exe --time <n> <frame> --out <block.json> [--settings <matrix.json>] [--only <event>[,<event>]] [--resident]
//              [--settle]
//     (--settings: its first case, so no constant-byte check, as --settings' own runs; an event whose constant bytes
//     differ from the dump's is void: no row, never the time of a pass that returned early; a draw-hosted event's row
//     from before its callback to after it, with a row for each own pass and "<event>/host" (d3d11_draw_replay.md 6.1,
//     6.2), void when a run's own passes are not run 1's or its segments don't sum to its row (S11); --resident: the
//     compute events' befores set again from GPU-resident copies, as the draw-hosted events' always are (6.4); --settle:
//     the GPU idle before each sample; every sample with its clocks also in <block.json>.raw.tsv)
//   --synthetic-ao: the self test's own runs of this exe (--exact, --time) on its frames: the pre-check's one exemption
//   (N5), its synthetic AO shader's CRC in place of ssao00's; a real dump's AO event is then refused
//   replay.exe --settings <matrix.json> <frame> --out <dir>
//   --case <file.json | {json}> (--exact, --time): one --settings item (d3d11_draw_replay.md 3.5): "sss" / "lights" sss
//     Settings names, "ao" ShaderInjectData names (ssao_directions, _quality, _radius, _exact_depth, _auto_thickness,
//     _resolution, _temporal, _denoise), "bounce" LightBounceConstants names plus denoise / apply_per_pixel; the branch
//     keys set the runtime the C++ reads too (M4), each draw-hosted event prints its effective branch, and a branch key
//     whose branch is not reached is UNJUDGED; a cased event's constant bytes are not checked, its dump compare shown,
//     not counted. A key that is no field's refuses the event.
//   --chain 2 (--exact): ao.draw / bounce.sun_draw also run twice back to back, the second run reading the first's
//     history (the frame one on, the host's inputs alone set again), the pair twice: run 2 byte equal both times, its
//     outputs to --out's <event>~2, against --against's (3.5, S10)
//   --settings-fault (--exact): a control, an older dump's longer ao.settings read one field off and its noise as it stands
//     (old_settings.ps1)
//   --log-shaders (--exact, never --time): each event's draws and dispatches with their bound shaders' CRCs, tagged by
//     the open OwnPass (3.6, S6)
//   --crumbs (--exact, never --time): each draw-hosted replay's passes one at a time, a "crumb" line as each finishes
//     (Crumb); --debug-layer (never --time): the D3D11 debug layer on, its errors and warnings printed ("debug" lines)
//   replay.exe --arms <n> <frame> --out <file.json> --composite <cso> [--direct <cso>] [--settle]
//     (replay_arms.hpp, R-2385: the Light Bounce's composite against its per-draw apply on the frame's sun draws, each
//     arm's light compared and, n > 0, timed; the game's AO draw with the rays' beside theirs alone)
//   replay.exe --draws <frame>               a "draws" frame (pass_dump.hpp), every draw and dispatch again in order
//     (replay_draws.hpp); --draws-self-test <folder>: its own small frames, their controls (1 minute)
//   replay.exe --profile [<exe name> ...]                            the driver profile's filtering keys (NVAPI DRS, read only)
// Replayed: sss.compute (screen_space_shadows' Compute), ssr.build / ssr.resolve (ssr_hiz), ao_filter.filter, and the
// draw-hosted ones (d3d11_draw_replay.md 3): ao.draw and bounce.sun_draw through the modules' own callbacks (the tests'
// ReShade mock and a real CommandContext, ours as test\tw_screen_space_shadows tests.cpp:1451 and test\tw_unit_shadows
// tests.cpp:404), sss.lights through OnLightDraw; each over the game's state at its Begin (the event's host block) bound
// again, the event as the unit of replay and its inputs set again before each run (RenderDoc's partial replay, MIT; the
// state-at-a-call JSON as apitrace's, MIT). Each is replayed twice (byte equal, the same passes), with its own passes'
// names (OwnPass), its callback's CPU state and whether each output the dump's frame changed changed here too: one "draw"
// line each. Their befores go up once into GPU-resident initial copies, CopyResource'd into the live resources before
// each run (RenderDoc's initial states; 3.4): the host's resources, its shaders / views / states / layout (R-090: the
// second replay makes none) and the modules' own objects are kept across runs.
// Every DIFFERS line has its decoded differences: pixels apart, the largest (and its steps: unorm / uint steps, a
// float's ulps) and per channel a |delta| histogram (0 / <= 1 step / <= 4 / <= 16 / <= 2^-10 relative / more).
//   --older (--exact, --time): a recording from before fields were added at the end of the modules' settings (sss::Settings,
//     ShaderInjectData, LightBounceConstants, ssr_hiz's ResolveSettings) is read too, those fields at their defaults, and an
//     ao.draw whose host shader is another build's replacement of ssao00; no
//     constant bytes are checked then and the dump compare is another build's: for --time and for --against, never H0
// Listed, not replayed: smoke.map (its list's order differs run to run: an input).
// Before each pass the constant bytes it builds must be the dumped ones (pass_dump::Bytes against the expected): else
// that event's case is void and the field is named. Bend's race pixels (two waves of one dispatch writing different
// values to a pixel) come from the race-map build (run.ps1 compiles sss_bend*.cs_5_0.hlsl with BEND_SSS_RACE_MAP; outside
// the race pixels its outputs must equal the real build's dump, the proof it computes the same): outside them every byte
// must be equal; at them each output's value must be one writer's, all of its channels from that writer (the joint
// rule, design M4: tint's RGB is one store). Not one writer across outputs: occlusion, penumbra and tint are separate
// stores to separate UAVs, which two waves may interleave (WARP, 11-25: 7 of 665 race pixels held one writer's
// occlusion and another's penumbra). Unorm 8 and half: within 1 step, D3D's conversions may round or truncate.
// Overflow (more writers than the race map's slots): passes only if one of the kept gives it; lane against base
// (--against) only if both overflow, else the writers' multisets must match. The penumbra is judged by the real build
// only: the race-map build's may differ (its compile keeps the race record's registers live: seen on extended_find frames),
// so its race-build difference and its race pixels' writers are printed, not counted; instead the real build replays
// twice, byte equal outside the race pixels.
// An event this build can replay that is not replayed (an input not made, a module not prepared) fails the frame, unless
// --skip <name>[,<name>] names it; the events listed above as not replayed are listed, not failed. A blob whose size is
// not the one its name and its rows give refuses the frame. A recording whose bounce constants are not this build's
// LightBounceConstants size fails its event with "constant buffer size changed" (re-capture it, or --older). So do those from before
// the bounce's history followed what moves: 96 bytes then, 128 now. One whose sun draw had a motion of its own, or the ambient occlusion
// from the same march (RENODX_TW_ONE_MASK), refuses the event by name: neither is replayed.
// Downstream of Bend (sss_blur / sss_soft) runs again from the dump's occlusion and penumbra (injection): byte equal. A
// penumbra made in the event (no dump of it) is the replay's own: sss.soft is then byte equal outside the pixels whose
// taps read a penumbra race pixel (SoftReach: R-621's double-written pixels, empty once one writer a pixel lands).
// A texture an event makes (the first frame after a setting turns it on) is not one of its inputs: compared from the
// next frame on.
// Exit 0: every replayed event equal (and, for --self-test, every check and control as it must be). Exit 9 (GpuStop): a
// readback or a GPU wait failed, the run stopped with no verdict.
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#if __has_include(<nvapi.h>)
#include <nvapi.h>
#include <NvApiDriverSettings.h>
#endif
#include "../tw_device.hpp"
#include "src/games/twattila/ao_filter.hpp"
#include "src/games/twattila/ao_pass.hpp"
#include "src/games/twattila/light_bounce.hpp"
#include "src/games/twattila/screen_space_lights.hpp"
#include "src/games/twattila/shared.h"
#include "src/games/twattila/ssr_hiz.hpp"
#include "src/utils/detour.hpp"
#include "src/utils/hash.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "D3D11 pass replay";
// The exe is its own ReShade for the modules' logs (pass_dump's lines printed).
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
}

using Microsoft::WRL::ComPtr;
using json = nlohmann::json;
namespace fs = std::filesystem;
namespace sss = twattila::screen_space_shadows;
namespace ssr = twattila::ssr_hiz;
namespace aof = twattila::ao_filter;
namespace dump = twattila::pass_dump;
namespace ao = twattila::ao_pass;
namespace bounce = twattila::light_bounce;
namespace lights = twattila::screen_space_lights;
namespace action = renodx::utils::command_action;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
// --resident: the compute events' befores set again from GPU-resident initial copies (6.1, 6.4; the draw-hosted events'
// always are); --settle: the GPU idle (Flush, then an event query waited on) before each sample's first stamp.
static bool resident_compute = false;
static bool settle = false;
static int failures = 0;
// --debug-layer: the debug layer's queue (its errors, warnings and corruption stored; null: no debug layer).
static ComPtr<ID3D11InfoQueue> info_queue;

#define CHECK(condition)                                                    \
  do {                                                                      \
    if (!(condition)) {                                                     \
      std::printf("FAIL line %d: %s\n", __LINE__, #condition);              \
      ++failures;                                                           \
    }                                                                       \
  } while (false)

// ---- The dump's frame -------------------------------------------------------------------------------------------------

struct Subresource {
  UINT index = 0;
  UINT width = 1;
  UINT height = 1;
  UINT depth = 1;
  UINT row_bytes = 0;
  UINT rows = 1;
  std::vector<uint8_t> data;
  std::string blob;  // its file in blobs
};

struct Copy {
  std::string id;  // the native resource (one id: one replay resource in an event's host state)
  std::string kind;
  json desc;
  bool multisampled = false;
  std::vector<Subresource> subresources;
  std::string reason;  // a "draws" frame's (pass_dump.hpp): first, changed, drawn or again
};

// A copy's GPU-resident initial resource (made once with its bytes) and, for a host resource, the live one each run
// starts from it (draw-hosted events, 3.4).
struct Resident {
  ComPtr<ID3D11Resource> initial;
  ComPtr<ID3D11Resource> live;
  ComPtr<ID3D11Resource> input;  // --resident: a compute event's input (Input), apart from a host's live one (bound)
};

struct Frame {
  fs::path folder;
  json manifest;
  std::vector<Copy> copies;
  mutable std::map<size_t, Resident> resident;  // by copy index
  // A draw-hosted event's host shaders, views, states and input layout by "<event> <site> <what made it>" (BindHost).
  mutable std::map<std::string, ComPtr<ID3D11DeviceChild>> host_objects;
};

// BindHost's creates of host objects (R-090: a second run of an event makes none).
static size_t host_objects_made = 0;

static std::vector<uint8_t> ReadFile(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A subresource's blob into its data; a missing or short one: false (printed).
static bool ReadBlob(const fs::path& folder, Subresource* subresource) {
  const std::string& blob = subresource->blob;
  const size_t want = size_t{subresource->row_bytes} * subresource->rows * subresource->depth;
  subresource->data = ReadFile(folder / "blobs" / blob);
  // pass_dump's "<hash>_<size>.bin": a name without its size refuses the frame (R-076: stoull threw on one).
  constexpr std::string_view BIN = ".bin";
  const size_t mark = blob.rfind('_');
  const std::string_view digits = ((mark == std::string::npos || !blob.ends_with(BIN))
                                       ? std::string_view()
                                       : std::string_view(blob).substr(mark + 1, blob.size() - mark - 1 - BIN.size()));
  size_t named = 0;
  const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), named);
  if (digits.empty() || parsed.ec != std::errc() || parsed.ptr != digits.data() + digits.size()) {
    std::printf("%s: blob %s has no size in its name: refused\n", folder.string().c_str(), blob.c_str());
    return false;
  }
  if (subresource->data.size() != named || subresource->data.size() != want) {
    std::printf("%s: blob %s is %zu bytes (its name %zu, its rows %zu): refused\n", folder.string().c_str(), blob.c_str(), subresource->data.size(), named,
                want);
    return false;
  }
  return true;
}

// A frame folder (void without done.txt). `by_need`: a resource's bytes stay on the disk until ReadBlob (a "draws" frame's
// copies are more than the memory holds).
static bool LoadFrame(const fs::path& folder, Frame* frame, bool by_need = false) {
  if (!fs::exists(folder / "done.txt") || !fs::exists(folder / "manifest.json")) {
    std::printf("%s: no done.txt (void)\n", folder.string().c_str());
    return false;
  }
  frame->folder = folder;
  frame->manifest = json::parse(std::ifstream(folder / "manifest.json"));
  for (const auto& entry : frame->manifest["copies"]) {
    Copy copy = {.id = entry["id"], .kind = entry["kind"], .desc = entry["desc"], .multisampled = entry["multisampled"],
                 .reason = entry.value("reason", std::string())};
    for (const auto& sub : entry["subresources"]) {
      Subresource subresource = {.index = sub["index"], .width = sub["width"], .height = sub["height"], .depth = sub["depth"],
                                 .row_bytes = sub["row_bytes"], .rows = sub["rows"], .blob = sub["blob"]};
      const size_t want = size_t{subresource.row_bytes} * subresource.rows * subresource.depth;
      if (subresource.blob.empty() && want != 0) {
        std::printf("%s: a subresource of copy %zu has no blob (refused)\n", folder.string().c_str(), frame->copies.size());
        return false;
      }
      const bool later = by_need && copy.kind != "shader" && copy.kind != "bytes";
      if (!subresource.blob.empty() && !later && !ReadBlob(folder, &subresource)) return false;
      copy.subresources.push_back(std::move(subresource));
    }
    frame->copies.push_back(std::move(copy));
  }
  return true;
}

// An event's copy (before / after) of `name`; null: none.
static const Copy* Find(const Frame& frame, const json& event, const char* side, const std::string& name) {
  if (!event[side].contains(name)) return nullptr;
  const int index = event[side][name];
  return (index < 0) ? nullptr : &frame.copies[static_cast<size_t>(index)];
}

static double Value(const json& event, const std::string& name, double fallback = 0.0) {
  if (!event["values"].contains(name)) return fallback;
  const auto& value = event["values"][name];
  return value.is_boolean() ? (value.get<bool>() ? 1.0 : 0.0) : value.get<double>();
}

static std::vector<uint8_t> Bytes(const Frame& frame, const json& event, const std::string& name) {
  if (!event["bytes"].contains(name)) return {};
  const int index = event["bytes"][name];
  return frame.copies[static_cast<size_t>(index)].subresources[0].data;
}

// --older: recordings shorter than this build's settings are read.
static bool accept_older = false;

// `bytes` over `settings` (its defaults, or zeros): all of it, or with --older its first part, as the modules' settings only
// ever grew at their end (sss::Settings' lights_every fills a byte that was padding, 0 in every recording of D:\Dev\d11_dumps).
// False: another size.
template <typename T>
static bool ReadSettings(std::span<const uint8_t> bytes, T* settings) {
  if (bytes.size() != sizeof(T) && !(accept_older && !bytes.empty() && bytes.size() < sizeof(T))) return false;
  std::memcpy(settings, bytes.data(), bytes.size());
  return true;
}

// ---- GPU waits, stops and crumbs ------------------------------------------------------------------------------------

// --debug-layer's stored messages printed ("debug <severity> #<id>: <text>") and cleared; with none stored, or no debug
// layer, nothing. Its CORRUPTION and ERROR messages counted (the self test's bar under --debug-layer).
static size_t debug_errors = 0;
static void PrintDebugMessages() {
  if (!info_queue) return;
  constexpr std::array<const char*, 5> SEVERITIES = {"CORRUPTION", "ERROR", "WARNING", "INFO", "MESSAGE"};
  for (UINT64 index = 0; index < info_queue->GetNumStoredMessages(); ++index) {
    SIZE_T size = 0;
    info_queue->GetMessage(index, nullptr, &size);
    std::vector<uint8_t> bytes(size);
    auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
    if (FAILED(info_queue->GetMessage(index, message, &size))) continue;
    const auto severity = static_cast<size_t>(message->Severity);
    if (message->Severity <= D3D11_MESSAGE_SEVERITY_ERROR) ++debug_errors;
    std::printf("  debug %s #%d: %.*s\n", (severity < SEVERITIES.size()) ? SEVERITIES[severity] : "?", static_cast<int>(message->ID),
                static_cast<int>(message->DescriptionByteLength), message->pDescription);
  }
  if (const UINT64 dropped = info_queue->GetNumMessagesDiscardedByMessageCountLimit(); dropped != 0) {
    std::printf("  debug: %llu messages dropped (the queue's limit)\n", static_cast<unsigned long long>(dropped));
  }
  info_queue->ClearStoredMessages();
}

// A readback or a GPU wait that failed. The device may be gone (its removed reason printed: S_OK = not removed), and
// nothing read after it can be judged: before this stop a failed readback came back empty, and two empty ones compared
// equal (the 12-08 02:51 hardware run's "second real-build replay: equal" lines). The run stops here with its own exit
// code, which the jobs' verdicts read as INVALID, never as a verdict; stopping is the only safe response for a test exe
// whose every later line would compare nothing.
constexpr int EXIT_GPU_STOP = 9;
[[noreturn]] static void GpuStop(const std::string& what, HRESULT result) {
  const HRESULT removed = device->GetDeviceRemovedReason();
  std::printf("GPU STOP: %s failed (0x%08X), device removed reason 0x%08X (%s): no verdict (exit %d)\n", what.c_str(),
              static_cast<unsigned>(result), static_cast<unsigned>(removed), (removed == S_OK) ? "not removed" : "device lost", EXIT_GPU_STOP);
  PrintDebugMessages();
  std::exit(EXIT_GPU_STOP);
}

// The GPU idle: an event query ended, the context flushed, the query's GetData waited on (--settle's wait before a
// sample's first stamp, --crumbs' after each step). Each 10 s of waiting prints a line, `what` naming the work waited for.
// A GetData failure, a removed device or 30 s of waiting stops the run (GpuStop): the 12-08 03:55 hang's event query read
// "not yet" for 43 s after the driver's Event 153 and never failed, so only the job's time stop ended that run.
static void WaitIdle(const std::string& what) {
  constexpr auto LONGEST_WAIT = std::chrono::seconds(30);
  static ComPtr<ID3D11Query> idle;
  if (!idle) {
    const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_EVENT};
    if (const HRESULT result = device->CreateQuery(&desc, idle.GetAddressOf()); FAILED(result)) {
      GpuStop(what + ": its event query's CreateQuery", result);
    }
  }
  context->End(idle.Get());
  context->Flush();
  const auto start = std::chrono::steady_clock::now();
  auto next_line = start + std::chrono::seconds(10);
  for (HRESULT result = context->GetData(idle.Get(), nullptr, 0, 0); result != S_OK; result = context->GetData(idle.Get(), nullptr, 0, 0)) {
    if (FAILED(result)) {
      GpuStop(what + ": GetData", result);
    }
    if (const HRESULT removed = device->GetDeviceRemovedReason(); removed != S_OK) {
      GpuStop(what + ": the wait (the device was removed while waiting)", removed);
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - start >= LONGEST_WAIT) {
      GpuStop(std::format("{}: the wait ({} s without the GPU reaching it)", what, LONGEST_WAIT.count()), DXGI_ERROR_WAIT_TIMEOUT);
    }
    if (now >= next_line) {
      std::printf("  waiting for %s: %.0f s\n", what.c_str(), std::chrono::duration<double>(now - start).count());
      next_line += std::chrono::seconds(10);
    }
    std::this_thread::yield();
  }
  PrintDebugMessages();
}

// --crumbs (d2rc_1208): the 12-08 02:51 GPU reset came inside one unflushed batch of ao.draw's passes, which left no trace
// of the pass it hung in. With --crumbs (the shader log's hooks installed) each draw-hosted replay's steps run one at a
// time: before each step and after the event, the work issued so far is waited on (WaitIdle) and "crumb <event> <step>
// done <ms> ms (run <n>)" printed: ms the wall time since the last crumb (the step's calls and its GPU work), run n the
// event's nth replay in this process. The steps: "setup: make <id> (<kind> <size>, bind <flags>)" (a resource made,
// with its bytes but a bound depth stencil), "setup: restore <id>" (Restore's CopyResource or upload), "setup: the
// callback" (its work before its first pass), then each pass (before its first draw or dispatch, the hooks' OwnPass tag
// changed). The 12-08 03:55 hang was in the one "setup" step these replace. "crumb startup ..." is the shader log's
// probe draw (InstallShaderLog). The last crumb before a hang names the step before the one that hung.
static bool crumbs = false;
struct CrumbTrail {
  std::string event;  // the event replaying (empty: none)
  std::string pass;   // what was issued since the last crumb
  int run = 0;
  std::chrono::steady_clock::time_point since = {};
};
static CrumbTrail crumb_trail;
static std::map<std::string, int> crumb_runs;  // by event: its replays so far

// The crumb of the work since the last one; `next` the step that starts after it. Nothing outside a crumbed replay.
static void Crumb(const std::string& next) {
  if (crumb_trail.event.empty()) return;
  WaitIdle(std::format("crumb {} {}", crumb_trail.event, crumb_trail.pass));
  const auto now = std::chrono::steady_clock::now();
  std::printf("  crumb %s %s done %.3f ms (run %d)\n", crumb_trail.event.c_str(), crumb_trail.pass.c_str(),
              std::chrono::duration<double, std::milli>(now - crumb_trail.since).count(), crumb_trail.run);
  crumb_trail.pass = next;
  crumb_trail.since = now;
}

// ---- Resources from copies --------------------------------------------------------------------------------------------

// `bound` (a host state's, d3d11_draw_replay.md 3.1): a depth-stencil texture stays one, made without data: Restore fills
// it by CopyResource from its initial copy, the typeless texture made with its bytes (D3D11 takes no initial data and no
// UpdateSubresource for a depth-stencil; RenderDoc's d3d11_initstate.cpp, MIT, fills one the same way). Else the replay
// only reads it, through a view, so it is made as that typeless texture.
static ComPtr<ID3D11Resource> Make(const Copy& copy, bool bound = false) {
  const auto& d = copy.desc;
  ComPtr<ID3D11Resource> made;
  std::vector<D3D11_SUBRESOURCE_DATA> initial;
  for (const auto& subresource : copy.subresources) {
    if (subresource.data.empty()) return nullptr;
    initial.push_back({subresource.data.data(), subresource.row_bytes, subresource.row_bytes * subresource.rows});
  }
  Crumb(std::format("setup: make {} ({} {}, bind 0x{:X}{})", copy.id, copy.kind,
                    ((copy.kind == "buffer") ? std::format("{} B", d["ByteWidth"].get<UINT>())
                                             : std::format("{}x{} format {}", d["Width"].get<UINT>(), d["Height"].get<UINT>(), d["Format"].get<int>())),
                    d["BindFlags"].get<UINT>(), (bound ? ", bound" : "")));
  if (copy.kind == "buffer") {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = d["ByteWidth"], .Usage = D3D11_USAGE_DEFAULT, .BindFlags = d["BindFlags"],
                                    .MiscFlags = d["MiscFlags"].get<UINT>() & (D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS
                                                                               | D3D11_RESOURCE_MISC_BUFFER_STRUCTURED),
                                    .StructureByteStride = d["StructureByteStride"]};
    ComPtr<ID3D11Buffer> buffer;
    if (SUCCEEDED(device->CreateBuffer(&desc, initial.data(), buffer.GetAddressOf()))) made = buffer;
  } else if (copy.kind == "texture1d") {
    const D3D11_TEXTURE1D_DESC desc = {.Width = d["Width"], .MipLevels = d["MipLevels"], .ArraySize = d["ArraySize"],
                                       .Format = static_cast<DXGI_FORMAT>(d["Format"].get<int>()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = d["BindFlags"]};
    ComPtr<ID3D11Texture1D> texture;
    if (SUCCEEDED(device->CreateTexture1D(&desc, initial.data(), texture.GetAddressOf()))) made = texture;
  } else if (copy.kind == "texture2d") {
    if (copy.multisampled) return nullptr;
    UINT bind = d["BindFlags"];
    auto format = static_cast<DXGI_FORMAT>(d["Format"].get<int>());
    const bool depth_stencil = (bind & D3D11_BIND_DEPTH_STENCIL) != 0;
    const bool filled_by_restore = bound && depth_stencil;
    if (depth_stencil && !bound) {
      bind = (bind & ~static_cast<UINT>(D3D11_BIND_DEPTH_STENCIL)) | D3D11_BIND_SHADER_RESOURCE;
      // A depth format can not be a shader resource; its typeless one can, and is copied into it.
      format = static_cast<DXGI_FORMAT>(reshade::api::format_to_typeless(static_cast<reshade::api::format>(format)));
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = d["Width"], .Height = d["Height"], .MipLevels = d["MipLevels"], .ArraySize = d["ArraySize"],
                                       .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                       .MiscFlags = d["MiscFlags"].get<UINT>() & D3D11_RESOURCE_MISC_TEXTURECUBE};
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(device->CreateTexture2D(&desc, filled_by_restore ? nullptr : initial.data(), texture.GetAddressOf()))) {
      made = texture;
    }
  } else if (copy.kind == "texture3d") {
    const D3D11_TEXTURE3D_DESC desc = {.Width = d["Width"], .Height = d["Height"], .Depth = d["Depth"], .MipLevels = d["MipLevels"],
                                       .Format = static_cast<DXGI_FORMAT>(d["Format"].get<int>()), .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = d["BindFlags"]};
    ComPtr<ID3D11Texture3D> texture;
    if (SUCCEEDED(device->CreateTexture3D(&desc, initial.data(), texture.GetAddressOf()))) made = texture;
  }
  return made;
}

// `resource`'s contents set to `copy`'s (each subresource; the replay's own object of the same desc).
static void Upload(ID3D11Resource* resource, const Copy& copy) {
  for (const auto& subresource : copy.subresources) {
    if (subresource.data.empty()) continue;
    context->UpdateSubresource(resource, subresource.index, nullptr, subresource.data.data(), subresource.row_bytes, subresource.row_bytes * subresource.rows);
  }
}

// The draw-hosted events' fill (3.4): `resource` set to `copy` by CopyResource from the copy's GPU-resident initial
// resource, made once a frame (no upload a run); one that can't be made is uploaded.
static void Restore(const Frame& frame, ID3D11Resource* resource, const Copy* copy) {
  if (resource == nullptr || copy == nullptr) return;
  auto& initial = frame.resident[static_cast<size_t>(copy - frame.copies.data())].initial;
  if (!initial) {
    initial = Make(*copy);
  }
  Crumb(std::format("setup: restore {}", copy->id));
  if (initial && copy->kind == "buffer") {
    // A buffer that has grown since the dump (sss.lights_list's last row) keeps its own bytes past the dump's.
    context->CopySubresourceRegion(resource, 0, 0, 0, 0, initial.Get(), 0, nullptr);
  } else if (initial) {
    context->CopyResource(resource, initial.Get());
  } else {
    Upload(resource, *copy);
  }
}

// The compute events' fill: an upload each run (today's method, the default), or with --resident (6.1, 6.4) the draw-hosted
// events' Restore.
static void Fill(const Frame& frame, ID3D11Resource* resource, const Copy* copy) {
  if (resident_compute) {
    Restore(frame, resource, copy);
  } else if (resource != nullptr && copy != nullptr) {
    Upload(resource, *copy);
  }
}

// A compute event's input made from `copy`: made with its bytes each run (the default), or with --resident made once a
// frame and set again each run by Restore (no upload a run), as the draw-hosted events' host resources (3.4).
static ComPtr<ID3D11Resource> Input(const Frame& frame, const Copy& copy) {
  if (!resident_compute) return Make(copy);
  auto& input = frame.resident[static_cast<size_t>(&copy - frame.copies.data())].input;
  if (!input) {
    input = Make(copy);
  }
  Restore(frame, input.Get(), &copy);
  return input;
}

// A dumped view's resource with the view's format (the event's "<name>.view_format"); typeless depth read as its depth.
static ComPtr<ID3D11ShaderResourceView> MakeView(const Frame& frame, const json& event, const std::string& name, ComPtr<ID3D11Resource>* kept) {
  const Copy* copy = Find(frame, event, "before", name);
  if (copy == nullptr) return nullptr;
  *kept = Input(frame, *copy);
  if (!*kept) return nullptr;
  const auto format = static_cast<DXGI_FORMAT>(static_cast<int>(Value(event, name + ".view_format", -1)));
  const auto dimension = static_cast<D3D11_SRV_DIMENSION>(static_cast<int>(Value(event, name + ".view_dimension", D3D11_SRV_DIMENSION_TEXTURE2D)));
  D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = dimension};
  desc.Texture2D = {.MostDetailedMip = 0, .MipLevels = UINT_MAX};
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(kept->Get(), (static_cast<int>(format) < 0) ? nullptr : &desc, view.GetAddressOf());
  return view;
}

static ID3D11Resource* Of(ID3D11View* view) {
  if (view == nullptr) return nullptr;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  return resource.Get();  // the view holds it
}

// `resource` read back in `like`'s packing (its subresources' rows); a staging copy that can't be made or mapped stops
// the run (GpuStop): a readback never comes back short.
static std::vector<std::vector<uint8_t>> Read(ID3D11Resource* resource, const Copy& like) {
  std::vector<std::vector<uint8_t>> out;
  D3D11_RESOURCE_DIMENSION dimension = {};
  resource->GetType(&dimension);
  ComPtr<ID3D11Resource> staging;
  if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
    D3D11_BUFFER_DESC desc = {};
    static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
    desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> buffer;
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()); FAILED(result)) {
      GpuStop(std::format("readback: the staging CreateBuffer ({} bytes)", desc.ByteWidth), result);
    }
    staging = buffer;
  } else if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
    D3D11_TEXTURE2D_DESC desc = {};
    static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
    desc.Format = static_cast<DXGI_FORMAT>(like.desc["Format"].get<int>());
    const auto typeless = static_cast<DXGI_FORMAT>(reshade::api::format_to_typeless(static_cast<reshade::api::format>(desc.Format)));
    if (desc.Format == DXGI_FORMAT_D24_UNORM_S8_UINT || desc.Format == DXGI_FORMAT_D32_FLOAT || desc.Format == DXGI_FORMAT_D16_UNORM
        || desc.Format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT) {
      desc.Format = typeless;
    }
    desc = {.Width = desc.Width, .Height = desc.Height, .MipLevels = desc.MipLevels, .ArraySize = desc.ArraySize, .Format = desc.Format,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> texture;
    if (const HRESULT result = device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()); FAILED(result)) {
      GpuStop(std::format("readback: the staging CreateTexture2D ({} x {}, {} mips, format {})", desc.Width, desc.Height, desc.MipLevels,
                          static_cast<int>(desc.Format)),
              result);
    }
    staging = texture;
  } else {
    GpuStop(std::format("readback: a resource of dimension {} (no staging copy for it)", static_cast<int>(dimension)), E_NOTIMPL);
  }
  context->CopyResource(staging.Get(), resource);
  for (const auto& subresource : like.subresources) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (const HRESULT result = context->Map(staging.Get(), subresource.index, D3D11_MAP_READ, 0, &mapped); FAILED(result)) {
      GpuStop(std::format("readback: Map of subresource {}", subresource.index), result);
    }
    std::vector<uint8_t> data(size_t{subresource.row_bytes} * subresource.rows * subresource.depth);
    for (UINT slice = 0; slice < subresource.depth; ++slice) {
      for (UINT row = 0; row < subresource.rows; ++row) {
        std::memcpy(data.data() + ((size_t{slice} * subresource.rows) + row) * subresource.row_bytes,
                    static_cast<const uint8_t*>(mapped.pData) + (size_t{slice} * mapped.DepthPitch) + (size_t{row} * mapped.RowPitch), subresource.row_bytes);
      }
    }
    context->Unmap(staging.Get(), subresource.index);
    out.push_back(std::move(data));
  }
  return out;
}

// ---- Bend's race map --------------------------------------------------------------------------------------------------

struct RaceTuple {
  float occlusion;
  float penumbra;
  std::array<float, 3> tint;
  uint32_t dispatch;
};
static_assert(sizeof(RaceTuple) == 24);

// The race-map csos' writer slots a pixel (run.ps1 sets it for them and this build), in two buffers of half each.
#ifndef BEND_SSS_RACE_SLOTS
#error "BEND_SSS_RACE_SLOTS: build through run.ps1 (its race-map csos' slot count)"
#endif
constexpr uint32_t RACE_SLOTS = BEND_SSS_RACE_SLOTS;
constexpr uint32_t RACE_HALF = RACE_SLOTS / 2;
// Two halves; at most 20 (NIT a: at 4K more make each half pass 2 GB, which CreateBuffer refuses; `matching` holds a bit
// a slot).
static_assert(RACE_SLOTS >= 2 && RACE_SLOTS % 2 == 0 && RACE_SLOTS <= 20);
// The earlier race map's slot count: pixels above it are printed (its overflow).
constexpr uint32_t PREVIOUS_RACE_SLOTS = 4;

// The race-map build's Bend shaders (run.ps1's csos), both groupshared tiers (S1: BendShader's 1920 and *_short ones;
// a tree without the *_short embeds, the capture tree's, has the 1920 ones alone), and its buffers (bound at u4 / u5
// through the compute).
struct RaceMap {
  bool loaded = false;
  fs::path folder;  // the self test's runs of this exe take it too
  ComPtr<ID3D11ComputeShader> bend;
  std::array<ComPtr<ID3D11ComputeShader>, 4> bend_extended;
  ComPtr<ID3D11ComputeShader> bend_short;
  std::array<ComPtr<ID3D11ComputeShader>, 4> bend_extended_short;
  // The PCSS soft form's reach probe (test/tw_sss_pcss/sss_soft_reach.cs_5_0.hlsl: SoftReach's mask from the pass's taps).
  ComPtr<ID3D11ComputeShader> soft_reach;
  UINT width = 0;
  UINT height = 0;
  ComPtr<ID3D11Buffer> count;
  ComPtr<ID3D11UnorderedAccessView> count_uav;
  std::array<ComPtr<ID3D11Buffer>, 2> tuples;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> tuples_uavs;
};
static RaceMap race_map;

// Only run.ps1's race_map_s<RACE_SLOTS> or race_map_s<RACE_SLOTS>_all folder (NIT b): another slot count's csos write past
// this build's buffers, and D3D11 drops out-of-bounds UAV writes without a word.
static bool LoadRaceMap(const fs::path& folder) {
  const fs::path& named = (folder.has_filename() ? folder : folder.parent_path());
  if (const auto name = std::format("race_map_s{}", RACE_SLOTS); named.filename() != name && named.filename() != name + "_all") {
    std::printf("race map: %s is not a %s or %s_all folder (refused: another -RaceSlots' csos)\n", folder.string().c_str(), name.c_str(),
                name.c_str());
    return false;
  }
  race_map.folder = folder;
  const auto shader = [&](const char* name, ComPtr<ID3D11ComputeShader>* made) {
    const auto code = ReadFile(folder / (std::string(name) + ".race_map.cso"));
    return !code.empty() && SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, made->GetAddressOf()));
  };
  race_map.loaded = shader("sss_bend", &race_map.bend) && (!sss::SOFT_READS_SUN || shader("sss_soft_reach", &race_map.soft_reach));
  for (size_t index = 0; race_map.loaded && index < 4; ++index) race_map.loaded = shader(sss::internal::EXTENDED_NAMES[index], &race_map.bend_extended[index]);
#if __has_include(<embed/sss_bend_short.h>)
  race_map.loaded = race_map.loaded && shader("sss_bend_short", &race_map.bend_short);
  for (size_t index = 0; race_map.loaded && index < 4; ++index) {
    race_map.loaded = shader((std::string(sss::internal::EXTENDED_NAMES[index]) + "_short").c_str(),
                             &race_map.bend_extended_short[index]);
  }
#endif
  if (!race_map.loaded) std::printf("race map: its csos are missing in %s\n", folder.string().c_str());
  return race_map.loaded;
}

// Per pixel: its writers (count) and up to RACE_SLOTS tuples.
struct RaceResult {
  std::vector<uint32_t> count;
  std::array<std::vector<RaceTuple>, 2> tuples;  // slots [0, RACE_HALF) and [RACE_HALF, RACE_SLOTS), RACE_HALF a pixel
  const RaceTuple& Tuple(size_t pixel, uint32_t slot) const { return tuples[slot / RACE_HALF][(pixel * RACE_HALF) + (slot % RACE_HALF)]; }
  // Two writers of one dispatch that wrote different values, or more than the slots: the pixel's value is either one
  // (writers of different dispatches are ordered: the later dispatch's value is the pixel's).
  bool Raced(size_t pixel) const {
    const uint32_t writers = count[pixel];
    if (writers > RACE_SLOTS) return true;
    for (uint32_t a = 0; a < writers; ++a) {
      for (uint32_t b = a + 1; b < writers; ++b) {
        const RaceTuple& first = Tuple(pixel, a);
        const RaceTuple& second = Tuple(pixel, b);
        if (first.dispatch == second.dispatch && std::memcmp(&first, &second, sizeof(RaceTuple)) != 0) return true;
      }
    }
    return false;
  }
};

// False (printed) when its buffers can't be made: the event then has no race map.
static bool BindRaceMap(UINT width, UINT height) {
  // x86 (NIT c): its buffers and their readback past 1 GiB do not fit the process (4K's are ~3.2 GB); the self test's do.
  if (const uint64_t bytes = 2 * uint64_t{width} * height * (4 + (2 * RACE_HALF * sizeof(RaceTuple))); sizeof(void*) == 4 && bytes > (uint64_t{1} << 30)) {
    std::printf("race map: %llu MB of buffers and readback, past x86's 1 GiB (refused: the amd64 build runs it)\n",
                static_cast<unsigned long long>(bytes >> 20));
    return false;
  }
  if (race_map.width != width || race_map.height != height) {
    const auto buffer = [&](UINT stride, UINT count, ComPtr<ID3D11Buffer>* made, ComPtr<ID3D11UnorderedAccessView>* uav) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = stride * count, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = stride};
      if (const HRESULT hr = device->CreateBuffer(&desc, nullptr, made->ReleaseAndGetAddressOf()); FAILED(hr)) {
        std::printf("race map: CreateBuffer of %u bytes failed (0x%08lx)\n", desc.ByteWidth, static_cast<unsigned long>(hr));
        return false;
      }
      if (const HRESULT hr = device->CreateUnorderedAccessView(made->Get(), nullptr, uav->ReleaseAndGetAddressOf()); FAILED(hr)) {
        std::printf("race map: CreateUnorderedAccessView failed (0x%08lx)\n", static_cast<unsigned long>(hr));
        return false;
      }
      return true;
    };
    const bool made = buffer(4, width * height, &race_map.count, &race_map.count_uav)
                      && buffer(sizeof(RaceTuple), width * height * RACE_HALF, &race_map.tuples[0], &race_map.tuples_uavs[0])
                      && buffer(sizeof(RaceTuple), width * height * RACE_HALF, &race_map.tuples[1], &race_map.tuples_uavs[1]);
    if (!made) {
      // Some buffers may be new and some gone: the next event makes them all again.
      race_map.width = 0;
      race_map.height = 0;
      return false;
    }
    race_map.width = width;
    race_map.height = height;
  }
  constexpr std::array<UINT, 4> ZERO = {};
  context->ClearUnorderedAccessViewUint(race_map.count_uav.Get(), ZERO.data());
  const std::array<ID3D11UnorderedAccessView*, 3> uavs = {race_map.count_uav.Get(), race_map.tuples_uavs[0].Get(), race_map.tuples_uavs[1].Get()};
  constexpr std::array<UINT, 3> KEEP = {UINT_MAX, UINT_MAX, UINT_MAX};
  context->CSSetUnorderedAccessViews(4, 3, uavs.data(), KEEP.data());
  return true;
}

static RaceResult ReadRaceMap() {
  constexpr std::array<ID3D11UnorderedAccessView*, 3> NONE = {};
  context->CSSetUnorderedAccessViews(4, 3, NONE.data(), nullptr);
  // Not Read: its bytes and this copy of them would stand side by side (1.6 GB a half at 4K).
  const auto read = [](ID3D11Buffer* buffer, auto* out) {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()); FAILED(result)) {
      GpuStop(std::format("race map: the staging CreateBuffer ({} bytes)", desc.ByteWidth), result);
    }
    context->CopyResource(staging.Get(), buffer);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (const HRESULT result = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped); FAILED(result)) {
      GpuStop("race map: Map of its staging buffer", result);
    }
    out->resize(desc.ByteWidth / sizeof((*out)[0]));
    std::memcpy(out->data(), mapped.pData, desc.ByteWidth);
    context->Unmap(staging.Get(), 0);
  };
  RaceResult result;
  read(race_map.count.Get(), &result.count);
  read(race_map.tuples[0].Get(), &result.tuples[0]);
  read(race_map.tuples[1].Get(), &result.tuples[1]);
  return result;
}

// A written value as the texture keeps it: unorm 8 (round to nearest) or half.
static uint32_t Quantize(float value, DXGI_FORMAT format) {
  if (format == DXGI_FORMAT_R16_FLOAT) return DirectX::PackedVector::XMConvertFloatToHalf(value);
  return static_cast<uint32_t>(std::lround(std::clamp(value, 0.f, 1.f) * 255.f));
}

// ---- Compare ----------------------------------------------------------------------------------------------------------

struct Compared {
  size_t bytes = 0;      // differing bytes outside the race pixels
  size_t first = SIZE_MAX;
};

// `got` against `want` byte for byte; with a race map for a Bend output (`channel`: 0 occlusion R8, 1 penumbra R16F,
// 2 tint RGBA8), its race pixels by its writers instead: each race pixel's bit of `matching` (one bit a writer slot)
// stays set only for the writers whose value, every channel of it, this output's `want` holds (the joint rule).
// A short or failed readback (fewer bytes or subresources than `want`, or more) differs by every byte one side lacks:
// a truncated --out file or an absent base never compares equal.
static Compared Compare(const std::vector<std::vector<uint8_t>>& got, const Copy& want, const RaceResult* race = nullptr, int channel = -1,
                        std::vector<uint32_t>* matching = nullptr) {
  Compared result;
  // A subresource one side lacks: its bytes and one more (an empty one differs too).
  for (size_t sub = want.subresources.size(); sub < got.size(); ++sub) {
    result.bytes += got[sub].size() + 1;
  }
  for (size_t sub = 0; sub < want.subresources.size(); ++sub) {
    const auto& expected = want.subresources[sub].data;
    if (sub >= got.size()) {
      result.bytes += expected.size() + 1;
      continue;
    }
    const auto& actual = got[sub];
    const size_t common = std::min(expected.size(), actual.size());
    result.bytes += std::max(expected.size(), actual.size()) - common;
    const size_t texel = ((want.subresources[sub].width == 0) ? 1 : std::max<size_t>(1, want.subresources[sub].row_bytes / want.subresources[sub].width));
    for (size_t byte = 0; byte < common; ++byte) {
      if (expected[byte] == actual[byte]) continue;
      const size_t pixel = byte / texel;
      if (race != nullptr && sub == 0 && pixel < race->count.size() && race->Raced(pixel)) continue;
      ++result.bytes;
      if (result.first == SIZE_MAX) {
        result.first = byte;
      }
    }
    if (result.first == SIZE_MAX && actual.size() != expected.size()) {
      result.first = common;
    }
    if (race != nullptr && sub == 0 && matching != nullptr) {
      const auto format = (channel == 1) ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R8_UNORM;
      for (size_t pixel = 0; pixel < race->count.size() && (pixel + 1) * texel <= expected.size(); ++pixel) {
        if (!race->Raced(pixel)) continue;
        for (uint32_t slot = 0; slot < std::min(race->count[pixel], RACE_SLOTS); ++slot) {
          const RaceTuple& tuple = race->Tuple(pixel, slot);
          bool holds = true;
          for (size_t component = 0; component < ((channel == 2) ? 3 : 1); ++component) {
            float value = tuple.tint[component];
            if (channel == 0) {
              value = tuple.occlusion;
            } else if (channel == 1) {
              value = tuple.penumbra;
            }
            if (value < 0.f) continue;  // not written by this writer
            uint32_t stored = 0;
            std::memcpy(&stored, expected.data() + (pixel * texel) + ((channel == 2) ? component : 0), (channel == 1) ? 2 : 1);
            const uint32_t quantized = Quantize(value, format);
            holds = holds && (std::max(stored, quantized) - std::min(stored, quantized)) <= 1;
          }
          if (!holds) {
            (*matching)[pixel] &= ~(1u << slot);
          }
        }
      }
    }
  }
  // Only a lacking subresource differed: its start.
  if (result.bytes != 0 && result.first == SIZE_MAX) {
    result.first = 0;
  }
  return result;
}

// A DIFFERS line's rest (S7): its differences decoded by format outside `skipped`'s race pixels: pixels apart, the largest
// (its steps: unorm / uint steps, a float's ulps, from a key whose difference counts them) and per channel the |delta|
// bins 0 / <= 1 step / <= 4 / <= 16 / <= 2^-10 relative / more. Buffers as 32-bit floats; other formats by byte. A short
// readback is named first.
static void PrintDifferences(const std::vector<std::vector<uint8_t>>& got, const Copy& expected, const RaceResult* skipped) {
  size_t got_bytes_total = 0;
  size_t want_bytes_total = 0;
  for (const auto& data : got) got_bytes_total += data.size();
  for (const auto& subresource : expected.subresources) want_bytes_total += subresource.data.size();
  if (got.size() != expected.subresources.size() || got_bytes_total != want_bytes_total) {
    std::printf(", readback of %zu subresources / %zu bytes (expected %zu / %zu)", got.size(), got_bytes_total, expected.subresources.size(),
                want_bytes_total);
  }
  const int format = (expected.desc.contains("Format") ? expected.desc["Format"].get<int>() : DXGI_FORMAT_R32_FLOAT);
  const auto decode = [format](const uint8_t* texel, size_t bytes, std::array<double, 4>* values, std::array<int64_t, 4>* keys) -> size_t {
    const auto half = [&](size_t index) {
      uint16_t bits = 0;
      std::memcpy(&bits, texel + (index * 2), 2);
      (*values)[index] = DirectX::PackedVector::XMConvertHalfToFloat(bits);
      (*keys)[index] = ((bits & 0x8000) ? -static_cast<int64_t>(bits & 0x7FFF) : (bits & 0x7FFF));
    };
    const auto word = [&](size_t index, bool real) {
      uint32_t bits = 0;
      std::memcpy(&bits, texel + (index * 4), 4);
      float value = 0.f;
      std::memcpy(&value, &bits, 4);
      (*values)[index] = (real ? static_cast<double>(value) : static_cast<double>(bits));
      (*keys)[index] = (real ? ((bits & 0x80000000u) ? -static_cast<int64_t>(bits & 0x7FFFFFFFu) : (bits & 0x7FFFFFFFu)) : bits);
    };
    switch (format) {
      case DXGI_FORMAT_R16G16B16A16_FLOAT:
      case DXGI_FORMAT_R16G16_FLOAT:
      case DXGI_FORMAT_R16_FLOAT:
        for (size_t index = 0; index < bytes / 2 && index < 4; ++index) half(index);
        return std::min<size_t>(bytes / 2, 4);
      case DXGI_FORMAT_R11G11B10_FLOAT: {
        uint32_t bits = 0;
        std::memcpy(&bits, texel, 4);
        DirectX::XMFLOAT3 value = {};
        const DirectX::PackedVector::XMFLOAT3PK packed(bits);
        DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&packed));
        *values = {value.x, value.y, value.z, 0.0};
        *keys = {bits & 0x7FF, (bits >> 11) & 0x7FF, bits >> 22, 0};
        return 3;
      }
      case DXGI_FORMAT_R32G32B32A32_UINT:
      case DXGI_FORMAT_R32G32_UINT:
      case DXGI_FORMAT_R32_UINT:
      case DXGI_FORMAT_R32G32B32A32_FLOAT:
      case DXGI_FORMAT_R32G32_FLOAT:
      case DXGI_FORMAT_R32_FLOAT:
        for (size_t index = 0; index < bytes / 4 && index < 4; ++index) {
          word(index, format != DXGI_FORMAT_R32G32B32A32_UINT && format != DXGI_FORMAT_R32G32_UINT && format != DXGI_FORMAT_R32_UINT);
        }
        return std::min<size_t>(bytes / 4, 4);
      default:  // unorm 8 (R8, RGBA8) and the rest: by byte
        for (size_t index = 0; index < bytes && index < 4; ++index) {
          (*values)[index] = texel[index] / 255.0;
          (*keys)[index] = texel[index];
        }
        return std::min<size_t>(bytes, 4);
    }
  };
  size_t pixels_apart = 0;
  double largest = 0.0;
  int64_t largest_steps = 0;
  std::array<std::array<size_t, 6>, 4> bins = {};
  size_t channels = 0;
  for (size_t sub = 0; sub < expected.subresources.size() && sub < got.size(); ++sub) {
    const auto& want_bytes = expected.subresources[sub].data;
    const auto& got_bytes = got[sub];
    const auto& subresource = expected.subresources[sub];
    // A buffer's texel: a word; a texture's from its row.
    const size_t texel = ((expected.kind == "buffer" || subresource.width == 0) ? 4 : std::max<size_t>(1, subresource.row_bytes / subresource.width));
    for (size_t pixel = 0; (pixel + 1) * texel <= std::min(want_bytes.size(), got_bytes.size()); ++pixel) {
      if (skipped != nullptr && sub == 0 && pixel < skipped->count.size() && skipped->Raced(pixel)) continue;
      std::array<double, 4> want_values = {};
      std::array<int64_t, 4> want_keys = {};
      std::array<double, 4> got_values = {};
      std::array<int64_t, 4> got_keys = {};
      channels = decode(want_bytes.data() + (pixel * texel), texel, &want_values, &want_keys);
      decode(got_bytes.data() + (pixel * texel), texel, &got_values, &got_keys);
      bool apart = false;
      for (size_t index = 0; index < channels; ++index) {
        const int64_t steps = std::abs(want_keys[index] - got_keys[index]);
        const double delta = std::fabs(want_values[index] - got_values[index]);
        apart = apart || steps != 0;
        if (steps > largest_steps || (steps == largest_steps && delta > largest)) {
          largest_steps = steps;
          largest = delta;
        }
        size_t bin = 5;
        if (steps <= 16) {
          bin = ((steps == 0) ? 0 : ((steps <= 1) ? 1 : ((steps <= 4) ? 2 : 3)));
        } else if (delta <= std::ldexp(std::max(std::fabs(want_values[index]), std::fabs(got_values[index])), -10)) {
          bin = 4;
        }
        ++bins[index][bin];
      }
      pixels_apart += (apart ? 1 : 0);
    }
  }
  std::printf(", %zu pixels apart, largest %.6g (%lld steps); |delta| bins 0 / <=1 / <=4 / <=16 / <=2^-10 rel / more:", pixels_apart, largest,
              static_cast<long long>(largest_steps));
  for (size_t index = 0; index < channels; ++index) {
    std::printf(" c%zu %zu/%zu/%zu/%zu/%zu/%zu", index, bins[index][0], bins[index][1], bins[index][2], bins[index][3], bins[index][4], bins[index][5]);
  }
}

// ---- The bound-shader log (d3d11_draw_replay.md 3.6, S6) ---------------------------------------------------------------

// Test only. The replay's own device's shader creates record each shader's CRC32 (renodx::utils::hash::ComputeCRC32 of
// the bytes it was made from); its context's draws and dispatches print the bound VS / PS or CS CRCs ("?": a shader no
// hooked create made, which fails the S6 rule closed), tagged by the open OwnPass ("host" outside one in a draw-hosted
// event, "game" elsewhere). The slots are d3d11.h's declaration order (ID3D11DeviceVtbl, ID3D11DeviceContextVtbl), each
// proven by the self test's control (5.3).
// - The creates: vtable slots, the pattern of test\tw_pass_timing\tests.cpp:107-120 (SetCreateQuery: written under
//   VirtualProtect, a STDMETHODCALLTYPE hook). The originals are kept by vtable address and slot; a slot that already
//   holds its hook is never saved (WARP and hardware devices may share one class vtable, and a hook kept as the
//   "original" would recurse).
// - The draws and dispatches: their d3d11.dll bodies, detoured (deviation from 3.6's slots, the reason of
//   src\games\twattila\context_hooks.hpp's bodies): each context has its table on its own heap and d3d11 writes it
//   again, the draw and dispatch slots at every Flush (explicit or a GetData's) to a second version of each body, back
//   at the next draw (12-07 WARP, scratchpad slotdiag.cpp; the 12-07 self test of slot hooks logged no draw). Both
//   versions are detoured: the table's now, then after a Flush; d3d11's own call from one into another is logged once,
//   by the outer hook. A body already detoured (a second device's, the same d3d11.dll) is not detoured again.
// Never with --time: a hook's CPU time between draws could leave the GPU idle inside a stamped window.
constexpr std::array<std::pair<size_t, const char*>, 12> SHADER_LOG_SLOTS = {{{12, "CreateVertexShader"},
                                                                              {15, "CreatePixelShader"},
                                                                              {18, "CreateComputeShader"},
                                                                              {12, "DrawIndexed"},
                                                                              {13, "Draw"},
                                                                              {20, "DrawIndexedInstanced"},
                                                                              {21, "DrawInstanced"},
                                                                              {38, "DrawAuto"},
                                                                              {39, "DrawIndexedInstancedIndirect"},
                                                                              {40, "DrawInstancedIndirect"},
                                                                              {41, "Dispatch"},
                                                                              {42, "DispatchIndirect"}}};
static std::map<void**, std::map<size_t, void*>> shader_log_originals;  // by vtable: the creates' slots before the hooks
// The draw and dispatch bodies' trampolines: by SHADER_LOG_SLOTS index, the version (the table's at the first install,
// after a Flush); `shader_log_bodies` each detoured body's address, by index.
constexpr size_t SHADER_LOG_VERSIONS = 2;
static std::array<std::array<void*, SHADER_LOG_VERSIONS>, SHADER_LOG_SLOTS.size()> shader_log_trampolines = {};
static std::array<std::vector<void*>, SHADER_LOG_SLOTS.size()> shader_log_bodies;
static std::vector<renodx::utils::detour::Function> shader_log_detours;
static int shader_log_depth = 0;  // hooks entered on the replay's thread (one thread: the only one on its context)
static std::map<const void*, uint32_t> shader_crcs;                      // by shader object
static std::map<std::string, size_t> shader_log_calls;                   // by call name: calls whose shaders were all known
static std::string shader_log_event;                                     // the event whose calls print (empty: none)
static std::vector<std::string> shader_log_lines;

static void* ShaderLogOriginal(void* object, size_t slot) { return shader_log_originals[*reinterpret_cast<void***>(object)][slot]; }

template <size_t SLOT>
static HRESULT STDMETHODCALLTYPE CreateShaderHook(ID3D11Device* self, const void* code, SIZE_T size, ID3D11ClassLinkage* linkage, void** made) {
  using Create = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, void**);
  const HRESULT result = reinterpret_cast<Create>(ShaderLogOriginal(self, SLOT))(self, code, size, linkage, made);
  if (SUCCEEDED(result) && made != nullptr && *made != nullptr) {
    shader_crcs[*made] = renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(code), size);
    ++shader_log_calls[(SLOT == 12) ? "CreateVertexShader" : ((SLOT == 15) ? "CreatePixelShader" : "CreateComputeShader")];
  }
  return result;
}

template <size_t INDEX, size_t VERSION, typename... Arguments>
static void STDMETHODCALLTYPE DrawHook(ID3D11DeviceContext* self, Arguments... arguments) {
  constexpr auto CALL = SHADER_LOG_SLOTS[INDEX];
  using Call = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, Arguments...);
  const auto original = reinterpret_cast<Call>(shader_log_trampolines[INDEX][VERSION]);
  if (shader_log_depth != 0) {
    original(self, arguments...);
    return;
  }
  ++shader_log_depth;
  const auto crc_of = [](ID3D11DeviceChild* shader) {
    if (shader == nullptr) return std::string("-");
    const auto found = shader_crcs.find(shader);
    shader->Release();
    return (found == shader_crcs.end()) ? std::string("?") : std::format("0x{:08X}", found->second);
  };
  std::string shaders;
  if (std::string_view(CALL.second).starts_with("Dispatch")) {
    ID3D11ComputeShader* compute = nullptr;
    self->CSGetShader(&compute, nullptr, nullptr);
    shaders = "cs " + crc_of(compute);
  } else {
    ID3D11VertexShader* vertex = nullptr;
    ID3D11PixelShader* pixel = nullptr;
    self->VSGetShader(&vertex, nullptr, nullptr);
    self->PSGetShader(&pixel, nullptr, nullptr);
    shaders = std::format("vs {} ps {}", crc_of(vertex), crc_of(pixel));
  }
  if (shaders.find('?') == std::string::npos) {
    ++shader_log_calls[CALL.second];
  }
  if (!shader_log_event.empty() || !crumb_trail.event.empty()) {
    auto& timing = twattila::pass_timing::internal::state;
    std::string tag = "game";
    {
      const std::lock_guard lock(timing.mutex);
      if (timing.own_open && !timing.commands.empty() && timing.commands.back().role == twattila::pass_timing::internal::Role::OWN) {
        tag = timing.commands.back().kind;
      } else if (timing.in_frame.load()) {
        tag = "host";
      }
    }
    // --crumbs: this call starts another pass, so the work before it is waited on first.
    if (!crumb_trail.event.empty() && tag != crumb_trail.pass) {
      Crumb(tag);
    }
    if (!shader_log_event.empty()) {
      shader_log_lines.push_back(std::format("shaders {} {}: {} {}", shader_log_event, tag, CALL.second, shaders));
      std::printf("  %s\n", shader_log_lines.back().c_str());
    }
  }
  original(self, arguments...);
  --shader_log_depth;
}

// One version's draw and dispatch hooks, by SHADER_LOG_SLOTS index - 3.
template <size_t VERSION>
static std::array<void*, SHADER_LOG_SLOTS.size() - 3> DrawHooks() {
  return {reinterpret_cast<void*>(&DrawHook<3, VERSION, UINT, UINT, INT>), reinterpret_cast<void*>(&DrawHook<4, VERSION, UINT, UINT>),
          reinterpret_cast<void*>(&DrawHook<5, VERSION, UINT, UINT, UINT, INT, UINT>), reinterpret_cast<void*>(&DrawHook<6, VERSION, UINT, UINT, UINT, UINT>),
          reinterpret_cast<void*>(&DrawHook<7, VERSION>), reinterpret_cast<void*>(&DrawHook<8, VERSION, ID3D11Buffer*, UINT>),
          reinterpret_cast<void*>(&DrawHook<9, VERSION, ID3D11Buffer*, UINT>), reinterpret_cast<void*>(&DrawHook<10, VERSION, UINT, UINT, UINT>),
          reinterpret_cast<void*>(&DrawHook<11, VERSION, ID3D11Buffer*, UINT>)};
}

// `source` compiled for `target` (empty, printed: it failed).
static std::vector<uint8_t> Compile(const std::string& source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, 0, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("D3DCompile failed: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return {};
  }
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {bytes, bytes + code->GetBufferSize()};
}

// The hooks for `hooked_device` and `hooked_context` (main's device right after its creation, the self test's second
// device); returns the slots written plus the bodies detoured, or none (printed): a third version of a body, or Detours
// failed, or the probe's vertex shader could not be made. Flushes the context and issues one valid draw of no vertices
// (the state cleared after) to read the bodies' versions.
static std::optional<size_t> InstallShaderLog(ID3D11Device* hooked_device, ID3D11DeviceContext* hooked_context) {
  // The probe draw binds a vertex shader and a topology: the bare Draw(0, 0) it replaces failed the debug layer's
  // #341 / #362 / #365 and preceded nvlddmkm 153 engine resets on the RTX 5090 (r052's 50ed09b8c; d2rc_1208's 03:55
  // hang, the first wait after it). Made before the hooks below (a new device's shader log does not count it).
  const auto probe_code = Compile("float4 main() : SV_Position { return 0; }", "vs_5_0");
  ComPtr<ID3D11VertexShader> probe;
  if (probe_code.empty() || FAILED(hooked_device->CreateVertexShader(probe_code.data(), probe_code.size(), nullptr, probe.GetAddressOf()))) {
    std::printf("shader log: the probe draw's vertex shader could not be made\n");
    return std::nullopt;
  }
  size_t written = 0;
  const auto patch = [&](void* object, std::initializer_list<std::pair<size_t, void*>> hooks) {
    void** vtable = *reinterpret_cast<void***>(object);
    auto& saved = shader_log_originals[vtable];
    for (const auto& [slot, hook] : hooks) {
      if (vtable[slot] == hook) continue;
      ++written;
      saved[slot] = vtable[slot];
      DWORD protection = 0;
      VirtualProtect(&vtable[slot], sizeof(void*), PAGE_READWRITE, &protection);
      vtable[slot] = hook;
      VirtualProtect(&vtable[slot], sizeof(void*), protection, &protection);
    }
  };
  patch(hooked_device, {{SHADER_LOG_SLOTS[0].first, reinterpret_cast<void*>(&CreateShaderHook<12>)},
                        {SHADER_LOG_SLOTS[1].first, reinterpret_cast<void*>(&CreateShaderHook<15>)},
                        {SHADER_LOG_SLOTS[2].first, reinterpret_cast<void*>(&CreateShaderHook<18>)}});
  // The bodies: the table's now, after a Flush, after a draw (d3d11 settles the table back); each new one detoured.
  const std::array<std::array<void*, SHADER_LOG_SLOTS.size() - 3>, SHADER_LOG_VERSIONS> hooks = {DrawHooks<0>(), DrawHooks<1>()};
  const size_t first_new = shader_log_detours.size();
  void* const* table = *reinterpret_cast<void* const* const*>(hooked_context);
  for (const int step : {0, 1, 2}) {
    if (step == 1) hooked_context->Flush();
    if (step == 2) {
      hooked_context->VSSetShader(probe.Get(), nullptr, 0);
      hooked_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
      hooked_context->Draw(0, 0);
      hooked_context->ClearState();
    }
    for (size_t index = 3; index < SHADER_LOG_SLOTS.size(); ++index) {
      void* body = table[SHADER_LOG_SLOTS[index].first];
      auto& bodies = shader_log_bodies[index];
      if (std::ranges::find(bodies, body) != bodies.end()) continue;
      if (bodies.size() == SHADER_LOG_VERSIONS) {
        std::printf("shader log: a third body for %s\n", SHADER_LOG_SLOTS[index].second);
        return std::nullopt;
      }
      shader_log_trampolines[index][bodies.size()] = body;
      shader_log_detours.emplace_back(&shader_log_trampolines[index][bodies.size()], hooks[bodies.size()][index - 3],
                                      renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE);
      bodies.push_back(body);
    }
  }
  if (shader_log_detours.size() == first_new) return written;
  try {
    renodx::utils::detour::Install(std::span(shader_log_detours).subspan(first_new));
  } catch (const std::exception& error) {
    std::printf("shader log: the detours: %s\n", error.what());
    return std::nullopt;
  }
  return written + (shader_log_detours.size() - first_new);
}

// ---- The events -------------------------------------------------------------------------------------------------------

// Overrides for --settings and --case (3.5): by event, its fields by name ("sss": sss.compute's Settings, "lights":
// sss.lights' Settings, "ao": ShaderInjectData's, "bounce": LightBounceConstants' and the runtime's branch keys).
static json settings_override;
// --chain 2 (3.5, S10): 1 while the second run of a chain replays (its host inputs alone set again, the frame one on).
static int chain_run = 0;
// The self test's CONTROL (pcss2 N2): the PCSS soft pass with its camera (b0: 0) or its sun (b1: 1) left unbound; -1: both bound.
static int soft_unbound_slot = -1;

// An event's --settings / --case values; null: none.
static const json* CaseOf(const std::string& event_name) {
  const auto key = [&]() -> const char* {
    if (event_name == "sss.compute") return "sss";
    if (event_name == "sss.lights") return "lights";
    if (event_name == "ao.draw") return "ao";
    if (event_name == "bounce.sun_draw") return "bounce";
    return nullptr;
  }();
  return (key != nullptr && settings_override.contains(key)) ? &settings_override[key] : nullptr;
}

// Its constant buffers' expected bytes (pass_dump::Bytes checks them before the upload); none with --older, for an event with
// --case values or a chain's second run (its bytes are not the dump's), so no mismatch either.
static void Expect(const Frame& frame, const json& event, std::initializer_list<const char*> names) {
  auto& state = dump::internal::state;
  state.expected.clear();
  state.mismatches.clear();
  if (chain_run != 0 || accept_older || CaseOf(event["name"]) != nullptr) {
    dump::internal::checking.store(false);
    return;
  }
  for (const char* name : names) {
    const auto bytes = Bytes(frame, event, name);
    if (!bytes.empty()) state.expected[name] = bytes;
  }
  dump::internal::checking.store(true);
}

// An event's outputs after the replay, by name (the replay's own objects).
using Outputs = std::vector<std::pair<std::string, ID3D11Resource*>>;

struct Replayed {
  bool replayed = false;
  std::string why;            // not replayed / void
  Outputs outputs;
  RaceResult race;            // sss.compute with the race map
  bool raced = false;
  bool injected = false;      // sss.soft from the dump's occlusion (and penumbra)
  // > 0: sss.soft read a penumbra this replay made (made in the event, not in the dump: nothing to inject), its soft
  // radius in pixels: SoftReach's pixels are not judged by bytes. The camera and sun it read (the PCSS form's reach probe).
  float soft_reach_radius = 0.f;
  ComPtr<ID3D11Buffer> soft_camera;
  ComPtr<ID3D11Buffer> soft_lighting;
  bool soft_read_sun = false;  // the smoothing pass was the PCSS soft form (the camera at b0, the sun at b1)
  std::vector<std::string> mismatches;  // constant bytes
  // Draw-hosted events: a mock call threw (the device's state unknown: the frame's later events not judged); their own
  // passes' names as run and as their branch expects them; their callbacks' CPU state; outputs compared with a host
  // copy instead of the dump's after (ao.previous_camera: its after is taken before KeepCamera, 2.2).
  bool threw = false;
  std::vector<std::string> passes;
  std::vector<std::string> expected_passes;
  // Its own stamps' segments in order (own_stamps[i] to [i + 1]): the OwnPass's name, "host" for the host command's GAME
  // and REST ones (6.2); `unstamped`: a mark found the stamps run out.
  std::vector<std::string> segments;
  bool unstamped = false;
  // --case: its branch keys whose branch was not reached ("case <key>: branch not reached": UNJUDGED, M4); a branch key
  // reached when a pass with `pass` in its name ran exactly when `on` (checked once its passes are known); its effective
  // branch (printed).
  std::vector<std::string> unreached;
  struct BranchPass {
    std::string key;
    std::string pass;
    bool on = false;
  };
  std::vector<BranchPass> branch_passes;
  std::string branch;
  std::vector<std::pair<std::string, bool>> checks;
  std::map<std::string, const Copy*> against_host;
};

// --time's timestamps, ended right before and after an event's module entry (its inputs' uploads not timed).
static std::array<ID3D11Query*, 2> stamps = {};
// A draw-hosted event's own-pass stamps (Time Each Pass driven in this process, 6.2): one before each of its commands
// (the host's GAME, each OwnPass's OWN and REST), one after the event.
static std::vector<ComPtr<ID3D11Query>> own_stamps;

// In a draw-hosted event (Time Each Pass in its frame) --time's row is its own stamps' span: its first stamp before the
// host command, its last after the event, so the passes' segments sum to the row (S11).
static void Stamp(size_t index) {
  if (stamps[index] == nullptr) return;
  if (index == 0 && settle) {
    WaitIdle("the settle before a sample");
  }
  auto& timing = twattila::pass_timing::internal::state;
  if (!timing.in_frame.load()) {
    context->End(stamps[index]);
    return;
  }
  const std::lock_guard lock(timing.mutex);
  context->End(timing.stamps[(index == 0) ? 0 : timing.commands.size()].Get());
}

// `values` (an event's case, null: none) into sss's Settings; returns a key it doesn't know (empty: none).
static std::string ApplySettings(const json* values, sss::Settings* settings) {
  if (values == nullptr) return {};
  const std::map<std::string, float*> floats = {{"samples", &settings->samples}, {"thickness", &settings->thickness}, {"contrast", &settings->contrast},
                                                {"edge_threshold", &settings->edge_threshold}, {"hard_samples", &settings->hard_samples},
                                                {"fade_samples", &settings->fade_samples}, {"softness", &settings->softness},
                                                {"foliage_light", &settings->foliage_light}, {"sun_disk", &settings->sun_disk},
                                                {"thin_light", &settings->thin_light}, {"light_range", &settings->light_range}};
  const std::map<std::string, bool*> bools = {{"ignore_edges", &settings->ignore_edges}, {"precision_offset", &settings->precision_offset},
                                              {"sample_along_ray", &settings->sample_along_ray}, {"mirror_edges", &settings->mirror_edges},
                                              {"auto_thickness", &settings->auto_thickness}, {"coloured", &settings->coloured},
                                              {"lights_every", &settings->lights_every}};
  for (const auto& [key, value] : values->items()) {
    if (const auto found = floats.find(key); found != floats.end()) {
      *found->second = value.get<float>();
    } else if (const auto flag = bools.find(key); flag != bools.end()) {
      *flag->second = value.get<bool>();
    } else if (key == "debug_view") {
      settings->debug_view = value.get<int>();
    } else if (key == "lights") {
      settings->lights = value.get<uint32_t>();
    } else {
      return key;
    }
  }
  return {};
}

// Inputs kept alive through an event's replay.
struct Kept {
  std::vector<ComPtr<ID3D11Resource>> resources;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  ID3D11Resource* Add(ComPtr<ID3D11Resource> resource) {
    resources.push_back(std::move(resource));
    return resources.back().Get();
  }
};

// A module's own texture made from the event's before `name` (its object as the frame had them), viewed as `format`
// (unknown: the texture's own); left as it is without that before (sss.compute's and sss.lights' set-up, M3).
static void OwnTexture(const Frame& frame, const json& event, const char* name, ComPtr<ID3D11Texture2D>* texture,
                       ComPtr<ID3D11ShaderResourceView>* srv, DXGI_FORMAT format) {
  const Copy* copy = Find(frame, event, "before", name);
  if (copy == nullptr) return;
  ComPtr<ID3D11Resource> resource = Input(frame, *copy);
  if (!resource || FAILED(resource.As(texture))) return;
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  device->CreateShaderResourceView(texture->Get(), (format == DXGI_FORMAT_UNKNOWN) ? nullptr : &desc, srv->ReleaseAndGetAddressOf());
}

static Replayed ReplaySss(const Frame& frame, const json& event, Kept* kept, bool with_race_map) {
  Replayed out;
  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  const auto settings_bytes = Bytes(frame, event, "sss.settings_cpu");
  runtime.settings = {};
  if (!ReadSettings(settings_bytes, &runtime.settings)) return {.why = "sss.settings_cpu missing or of another build's size"};
  if (const auto unknown = ApplySettings(CaseOf("sss.compute"), &runtime.settings); !unknown.empty()) return {.why = "case sss." + unknown + ": not a key"};
  runtime.frame = static_cast<uint64_t>(Value(event, "sss.frame"));
  runtime.thin_frame = static_cast<uint64_t>(Value(event, "sss.thin_frame", -1.0));
  runtime.before_foliage_frame = static_cast<uint64_t>(Value(event, "sss.before_foliage_frame", -1.0));
  runtime.after_foliage_frame = static_cast<uint64_t>(Value(event, "sss.after_foliage_frame", -1.0));
  runtime.albedo_power = static_cast<float>(Value(event, "sss.albedo_power", 2.0));
  sss::foliage_material_bit = static_cast<uint32_t>(Value(event, "sss.foliage_material_bit"));
  twattila::frame_history::render_width.store(static_cast<uint32_t>(Value(event, "frame_history.render_width")));
  twattila::frame_history::render_height.store(static_cast<uint32_t>(Value(event, "frame_history.render_height")));
  twattila::frame_history::effect_share.store(static_cast<float>(Value(event, "frame_history.effect_share", 1.0)));
  const auto width = static_cast<UINT>(Value(event, "sss.width"));
  const auto height = static_cast<UINT>(Value(event, "sss.height"));
  if (!sss::internal::Prepare(device.Get(), width, height)) return {.why = "Prepare failed"};
  objects.uploaded = {};
  objects.uploaded_extended = {};

  ComPtr<ID3D11Resource> depth_resource;
  auto depth_view = MakeView(frame, event, "sss.depth_view", &depth_resource);
  if (!depth_view) return {.why = "no depth"};
  kept->Add(depth_resource);
  kept->views.push_back(depth_view);
  const auto buffer = [&](const char* name) -> ID3D11Buffer* {
    const Copy* copy = Find(frame, event, "before", name);
    return (copy == nullptr) ? nullptr : static_cast<ID3D11Buffer*>(kept->Add(Input(frame, *copy)));
  };
  ID3D11Buffer* camera = buffer("sss.camera");
  ID3D11Buffer* lighting = buffer("sss.lighting");
  const auto view = [&](const char* name) -> ID3D11ShaderResourceView* {
    ComPtr<ID3D11Resource> resource;
    auto made = MakeView(frame, event, name, &resource);
    if (!made) return nullptr;
    kept->Add(resource);
    kept->views.push_back(made);
    return made.Get();
  };
  ID3D11ShaderResourceView* colour = view("sss.colour");
  ID3D11ShaderResourceView* material = view("sss.material");
  // The module's own inputs: the foliage's depth copies, the banners' depth (their objects as the frame had them).
  const auto depth_read = [](const Copy* copy) {
    if (copy == nullptr) return DXGI_FORMAT_UNKNOWN;
    switch (static_cast<DXGI_FORMAT>(copy->desc["Format"].get<int>())) {
      case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
      case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_R32_FLOAT;
      case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
      case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_R16_UNORM;
      default: return DXGI_FORMAT_UNKNOWN;
    }
  };
  OwnTexture(frame, event, "sss.before_foliage", std::addressof(objects.before_foliage), std::addressof(objects.before_foliage_srv),
             depth_read(Find(frame, event, "before", "sss.before_foliage")));
  OwnTexture(frame, event, "sss.after_foliage", std::addressof(objects.after_foliage), std::addressof(objects.after_foliage_srv),
             depth_read(Find(frame, event, "before", "sss.after_foliage")));
  OwnTexture(frame, event, "sss.thin", std::addressof(objects.thin_texture), std::addressof(objects.thin_srv), DXGI_FORMAT_UNKNOWN);
  // Its outputs as they were before the event (Bend leaves the pixels it skips as they were).
  if (runtime.settings.sun_disk > 0.f && !objects.penumbra.uav) {
    sss::internal::MakeTexture(device.Get(), width, height, DXGI_FORMAT_R16_FLOAT, &objects.penumbra.uav, &objects.penumbra.srv);
  }
  if (runtime.settings.coloured && !objects.tint.uav) {
    sss::internal::MakeTexture(device.Get(), width, height, DXGI_FORMAT_R8G8B8A8_UNORM, &objects.tint.uav, &objects.tint.srv);
  }
  out.outputs = {{"sss.depth", Of(objects.depth_srv.Get())},         {"sss.arguments", objects.arguments.Get()},
                 {"sss.parameters", objects.parameters.Get()},       {"sss.occlusion", Of(objects.occlusion_srv.Get())},
                 {"sss.penumbra", Of(objects.penumbra.srv.Get())},   {"sss.tint", Of(objects.tint.srv.Get())},
                 {"sss.soft", Of(objects.soft_srv.Get())},           {"sss.lights_camera", objects.lights.camera.Get()}};
  for (const auto& [name, resource] : out.outputs) Fill(frame, resource, Find(frame, event, "before", name));

  const bool racing = with_race_map && race_map.loaded;
  // Both tiers swapped (S1: BendShader picks either by the count); the race map runs at 100 % render share only.
  const ComPtr<ID3D11ComputeShader> real_bend = objects.bend;
  const auto real_extended = objects.bend_extended;
#if __has_include(<embed/sss_bend_short.h>)
  const ComPtr<ID3D11ComputeShader> real_bend_short = objects.bend_short;
  const auto real_extended_short = objects.bend_extended_short;
#endif
  if (racing) {
    if (!BindRaceMap(width, height)) return {.why = "race map: its buffers could not be made"};
    objects.bend = race_map.bend;
    objects.bend_extended = race_map.bend_extended;
#if __has_include(<embed/sss_bend_short.h>)
    objects.bend_short = race_map.bend_short;
    objects.bend_extended_short = race_map.bend_extended_short;
#endif
  }
  Expect(frame, event, {"sss.shader_settings", "sss.extended_settings"});
  Stamp(0);
  sss::internal::Compute(context.Get(), depth_view.Get(), Value(event, "sss.msaa") != 0.0, camera, lighting,
                         static_cast<UINT>(Value(event, "sss.sun_direction", 1.0)), colour, material);
  Stamp(1);
  dump::internal::checking.store(false);
  out.mismatches = dump::internal::state.mismatches;
  if (racing) {
    out.race = ReadRaceMap();
    out.raced = true;
    objects.bend = real_bend;
    objects.bend_extended = real_extended;
#if __has_include(<embed/sss_bend_short.h>)
    objects.bend_short = real_bend_short;
    objects.bend_extended_short = real_extended_short;
#endif
  }
  // A texture made by this Compute (none before) is an output too.
  out.outputs[4].second = Of(objects.penumbra.srv.Get());
  out.outputs[5].second = Of(objects.tint.srv.Get());
  out.outputs[7].second = objects.lights.camera.Get();
  // Injection (downstream of Bend's race pixels): the smoothing pass again from the dump's occlusion and penumbra, so its
  // output compares byte for byte; Bend's own outputs compare from snapshots taken first.
  const bool soft = runtime.settings.sun_disk > 0.f && objects.penumbra.srv;
  if (soft || runtime.settings.softness > 0.f) {
    bool penumbra_injected = false;
    for (const size_t index : {size_t{3}, size_t{4}}) {
      ID3D11Resource* resource = out.outputs[index].second;
      const Copy* after = Find(frame, event, "after", out.outputs[index].first);
      if (resource == nullptr || after == nullptr) continue;
      penumbra_injected = penumbra_injected || index == 4;
      ComPtr<ID3D11Texture2D> snapshot;
      D3D11_TEXTURE2D_DESC desc = {};
      static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
      device->CreateTexture2D(&desc, nullptr, snapshot.GetAddressOf());
      context->CopyResource(snapshot.Get(), resource);
      Fill(frame, resource, after);
      out.outputs[index].second = kept->Add(snapshot);
    }
    // As screen_space_shadows.hpp Compute binds it: t3 sss_setup's parameters (the depth at infinity; 12-04 GPU run: left
    // out here, 10003 soft pixels apart at 4K); the PCSS form (SOFT_READS_SUN) also the camera at b0 and the sun at b1.
    const auto& smooth = soft ? objects.soft : objects.blur;
    const bool reads_sun = soft && sss::SOFT_READS_SUN;
    out.soft_read_sun = reads_sun;
    sss::internal::ComputeState::Bind(context.Get(), smooth.Get(),
                                      {objects.depth_srv.Get(), objects.occlusion_srv.Get(), soft ? objects.penumbra.srv.Get() : nullptr,
                                       objects.parameters_srv.Get()},
                                      {objects.soft_uav.Get()},
                                      {(reads_sun && soft_unbound_slot != 0) ? camera : nullptr, (reads_sun && soft_unbound_slot != 1) ? lighting : nullptr,
                                       objects.settings.Get(), nullptr, objects.extended_settings.Get()});
    context->Dispatch((objects.width + 7) / 8, (objects.height + 7) / 8, 1);
    sss::internal::ComputeState::Bind(context.Get(), nullptr, {}, {}, {});
    out.injected = true;
    if (soft && !penumbra_injected) {
      out.soft_reach_radius = objects.uploaded_extended.soft_radius;
      out.soft_camera = camera;
      out.soft_lighting = lighting;
    }
  }
  out.replayed = true;
  return out;
}

static Replayed ReplaySsrBuild(const Frame& frame, const json& event, Kept* kept) {
  ComPtr<ID3D11Resource> depth_resource;
  auto depth_view = MakeView(frame, event, "ssr.depth", &depth_resource);
  if (!depth_view) return {.why = "no depth"};
  kept->Add(depth_resource);
  kept->views.push_back(depth_view);
  D3D11_TEXTURE2D_DESC desc = {};
  ComPtr<ID3D11Texture2D> texture;
  depth_resource.As(&texture);
  texture->GetDesc(&desc);
  if (!ssr::internal::Prepare(device.Get(), desc.Width, desc.Height)) return {.why = "Prepare failed"};
  Replayed out;
  out.outputs = {{"ssr.pyramid", Of(ssr::internal::runtime.objects.pyramid.Get())}};
  Fill(frame, out.outputs[0].second, Find(frame, event, "before", "ssr.pyramid"));
  Stamp(0);
  ssr::internal::Build(context.Get(), depth_view.Get());
  Stamp(1);
  out.replayed = true;
  return out;
}

static Replayed ReplaySsrResolve(const Frame& frame, const json& event, Kept* kept) {
  auto& runtime = ssr::internal::runtime;
  auto& objects = runtime.objects;
  const Copy* target_copy = Find(frame, event, "before", "ssr.target");
  ComPtr<ID3D11Resource> depth_resource;
  auto depth_view = MakeView(frame, event, "ssr.depth", &depth_resource);
  if (target_copy == nullptr || !depth_view) return {.why = "no target or depth"};
  kept->Add(depth_resource);
  kept->views.push_back(depth_view);
  ID3D11Resource* target = kept->Add(Input(frame, *target_copy));
  ComPtr<ID3D11Texture2D> texture;
  D3D11_TEXTURE2D_DESC desc = {};
  if (target == nullptr || FAILED(target->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) return {.why = "target not made"};
  texture->GetDesc(&desc);
  D3D11_TEXTURE2D_DESC depth_desc = {};
  ComPtr<ID3D11Texture2D> depth_texture;
  depth_resource.As(&depth_texture);
  depth_texture->GetDesc(&depth_desc);
  if (!ssr::internal::Prepare(device.Get(), depth_desc.Width, depth_desc.Height) || !ssr::internal::PrepareResolve(device.Get(), desc)) {
    return {.why = "Prepare failed"};
  }
  runtime.frame = static_cast<uint64_t>(Value(event, "ssr.frame"));
  runtime.resolved_frame = static_cast<uint64_t>(Value(event, "ssr.resolved_frame", -1.0));
  runtime.history_index = static_cast<size_t>(Value(event, "ssr.history_index"));
  runtime.history_valid = Value(event, "ssr.history_valid") != 0.0;
  runtime.reset = Value(event, "ssr.reset", 1.0) != 0.0;
  runtime.denoise = Value(event, "ssr.denoise") != 0.0;
  twattila::frame_history::render_width.store(static_cast<uint32_t>(Value(event, "frame_history.render_width")));
  twattila::frame_history::render_height.store(static_cast<uint32_t>(Value(event, "frame_history.render_height")));
  // Older dumps have no resolve's 3D size: this frame's.
  const auto render_size = twattila::frame_history::RenderSize(depth_desc.Width, depth_desc.Height);
  runtime.resolved_size = {event["values"].value("ssr.resolved_width", render_size[0]), event["values"].value("ssr.resolved_height", render_size[1])};
  const auto own_buffer = [&](const char* name, ComPtr<ID3D11Buffer>* buffer) {
    const Copy* copy = Find(frame, event, "before", name);
    buffer->Reset();
    if (copy == nullptr) return;
    ComPtr<ID3D11Resource> made = Input(frame, *copy);
    if (made) made.As(buffer);
  };
  own_buffer("ssr.last_camera", &objects.last_camera);
  own_buffer("ssr.previous_camera", &objects.previous_camera);
  const Copy* camera_copy = Find(frame, event, "before", "ssr.camera");
  auto* camera = (camera_copy == nullptr) ? nullptr : static_cast<ID3D11Buffer*>(kept->Add(Input(frame, *camera_copy)));
  Replayed out;
  out.outputs = {{"ssr.target", target},
                 {"ssr.hit", Of(objects.hit_srv.Get())},
                 {"ssr.reflection_copy", objects.reflection_copy.Get()},
                 {"ssr.result", objects.result.Get()},
                 {"ssr.history_0", objects.histories[0].Get()},
                 {"ssr.history_1", objects.histories[1].Get()}};
  for (const auto& [name, resource] : out.outputs) {
    if (name != "ssr.target") Fill(frame, resource, Find(frame, event, "before", name));
  }
  Expect(frame, event, {"ssr.resolve_settings"});
  Stamp(0);
  ssr::internal::Resolve(context.Get(), target, depth_view.Get(), camera);
  Stamp(1);
  dump::internal::checking.store(false);
  out.mismatches = dump::internal::state.mismatches;
  out.outputs.push_back({"ssr.last_camera", objects.last_camera.Get()});
  out.outputs.push_back({"ssr.previous_camera", objects.previous_camera.Get()});
  out.replayed = true;
  return out;
}

static Replayed ReplayAoFilter(const Frame& frame, const json& event, Kept* kept) {
  auto& runtime = aof::internal::runtime;
  auto& objects = runtime.objects;
  const auto settings_bytes = Bytes(frame, event, "ao_filter.settings_cpu");
  if (settings_bytes.size() != sizeof(aof::Settings)) return {.why = "ao_filter.settings_cpu missing"};
  std::memcpy(&runtime.settings, settings_bytes.data(), sizeof(aof::Settings));
  ComPtr<ID3D11Resource> ao_resource;
  ComPtr<ID3D11Resource> depth_resource;
  auto game_ao = MakeView(frame, event, "ao_filter.game_ao", &ao_resource);
  auto depth = MakeView(frame, event, "ao_filter.depth", &depth_resource);
  const Copy* output = Find(frame, event, "before", "ao_filter.output");
  if (!game_ao || !depth || output == nullptr) return {.why = "no AO, depth or output"};
  kept->Add(ao_resource);
  kept->Add(depth_resource);
  kept->views.push_back(game_ao);
  kept->views.push_back(depth);
  if (!aof::internal::Prepare(device.Get(), output->desc["Width"], output->desc["Height"])) return {.why = "Prepare failed"};
  objects.uploaded = {};
  runtime.frame = static_cast<uint64_t>(Value(event, "ao_filter.frame"));
  runtime.filtered_frame = static_cast<uint64_t>(Value(event, "ao_filter.filtered_frame", -1.0));
  objects.history_index = static_cast<size_t>(Value(event, "ao_filter.history_index"));
  objects.filtered_size = {static_cast<UINT>(Value(event, "ao_filter.filtered_width")), static_cast<UINT>(Value(event, "ao_filter.filtered_height"))};
  twattila::frame_history::render_width.store(static_cast<uint32_t>(Value(event, "frame_history.render_width")));
  twattila::frame_history::render_height.store(static_cast<uint32_t>(Value(event, "frame_history.render_height")));
  objects.previous_camera.Reset();
  if (const Copy* copy = Find(frame, event, "before", "ao_filter.previous_camera"); copy != nullptr) Input(frame, *copy).As(&objects.previous_camera);
  const auto buffer = [&](const char* name) -> ID3D11Buffer* {
    const Copy* copy = Find(frame, event, "before", name);
    return (copy == nullptr) ? nullptr : static_cast<ID3D11Buffer*>(kept->Add(Input(frame, *copy)));
  };
  ID3D11Buffer* camera = buffer("ao_filter.camera");
  ID3D11Buffer* sun_mapping = buffer("ao_filter.sun_mapping");
  Replayed out;
  out.outputs = {{"ao_filter.history_0", objects.history[0].texture.Get()},
                 {"ao_filter.history_1", objects.history[1].texture.Get()},
                 {"ao_filter.output", objects.output.texture.Get()}};
  for (const auto& [name, resource] : out.outputs) Fill(frame, resource, Find(frame, event, "before", name));
  Expect(frame, event, {"ao_filter.shader_settings"});
  Stamp(0);
  aof::internal::Filter(context.Get(), game_ao.Get(), depth.Get(), Value(event, "ao_filter.msaa") != 0.0, camera, sun_mapping);
  Stamp(1);
  dump::internal::checking.store(false);
  out.mismatches = dump::internal::state.mismatches;
  out.outputs.push_back({"ao_filter.previous_camera", objects.previous_camera.Get()});
  out.replayed = true;
  return out;
}

// ---- Draw-hosted events (d3d11_draw_replay.md 3) ---------------------------------------------------------------------

// The events this build replays by their modules' internal entry points, those through their draw callbacks (3), and
// those it lists without replaying (the header's): every name --only / --skip may take.
constexpr std::array<const char*, 4> COMPUTE_EVENTS = {"sss.compute", "ssr.build", "ssr.resolve", "ao_filter.filter"};
constexpr std::array<const char*, 3> DRAW_HOSTED = {"ao.draw", "bounce.sun_draw", "sss.lights"};
constexpr std::array<const char*, 1> NOT_REPLAYED = {"smoke.map"};

// A frame counter's Value (UINT64_MAX is "none yet", which a double does not hold).
static uint64_t Counter(const json& event, const std::string& name) { return event["values"].value(name, uint64_t{0}); }

// The frame's first event of `name` (sss.compute's: the frame's depth, render size and share for the draw events' set-up,
// 3.3); null: none.
static const json* FindEvent(const Frame& frame, const std::string& name) {
  for (const auto& event : frame.manifest["events"]) {
    if (event["name"] == name) return &event;
  }
  return nullptr;
}

static bool SameBytes(const Copy& first, const Copy& second) {
  if (first.subresources.size() != second.subresources.size()) return false;
  for (size_t sub = 0; sub < first.subresources.size(); ++sub) {
    if (first.subresources[sub].data != second.subresources[sub].data) return false;
  }
  return true;
}

// A host state's replay resources by native id, each with the copy it was made from.
using HostResources = std::map<std::string, std::pair<ID3D11Resource*, const Copy*>>;

// Another test's changes to what BindHost makes, where the add-on's pipeline callbacks change what the game makes
// (test\tw_surface_targets): a pixel shader's code, a blend state, and each pixel shader once it is made.
struct MadeObjects {
  std::function<std::span<const uint8_t>(std::span<const uint8_t> code)> pixel_code;
  std::function<void(ID3D11PixelShader* shader, std::span<const uint8_t> code, std::span<const uint8_t> made_from)> pixel_shader;
  std::function<void(D3D11_BLEND_DESC* desc)> blend_state;
};
static MadeObjects made_objects;

// The game's state at a draw-hosted event's Begin (its host block, pass_dump.hpp's HostState) bound again on the context
// after ClearState (3.1): one replay resource a native id (two copies of one id with other bytes refuse the event), every
// view and state from its dumped desc words, each stage's shader from its dumped bytes, the input layout from its dumped
// elements with the vertex shader's bytes. OM before the views: the dumped state is past D3D11's hazard rules, so this
// order keeps it (a read-only depth view beside its own SRV). Empty: bound; else why the event is not judged.
// The shaders, views, states and layout are made on the event's first run and kept in the frame (R-090, 3.4; rd1_ SHOULD
// 7): the game keeps them across frames, so a later run (the second replay, D2's timed runs) creates nothing, no first-use
// shader compile inside a timed window, and D2's create hooks (3.6, S6) see each create once. Keyed by what made each one
// too (its bytes' CRC, its resource, its desc words): a self-test control's changed copy of the frame makes its own.
// `of_frame` (replay_draws.hpp): the frame's own resource a copy is of, instead of `resources`; any command then.
static std::string BindHost(const Frame& frame, const json& event, HostResources* resources,
                            const std::function<ID3D11Resource*(const Copy&)>& of_frame = {}) {
  const json& host = event["host"];
  context->ClearState();
  ComPtr<ID3D11DeviceContext1> context1;
  context.As(&context1);
  std::string refused;
  const auto refuse = [&](std::string why) {
    if (refused.empty()) {
      refused = std::move(why);
    }
  };
  const std::string event_label = (of_frame ? std::string("frame") : std::format("{}#{}", event["name"].get<std::string>(), event["index"].get<int>()));
  const auto keep = [&]<typename T>(const std::string& site, const std::string& made_from, ComPtr<T>* object,
                                    const auto& create) {
    auto& kept = frame.host_objects[std::format("{} {} {}", event_label, site, made_from)];
    if (!kept) {
      if (FAILED(create(object->ReleaseAndGetAddressOf()))) return false;
      kept = *object;
      ++host_objects_made;
    }
    return SUCCEEDED(kept.As(object));
  };
  const auto code_of = [](const std::vector<uint8_t>& code) {
    return std::format("{} {:08x}", code.size(), renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
  };
  const auto view_of = [](ID3D11Resource* viewed, const json& words) {
    return std::format("{} {}", static_cast<void*>(viewed), words.dump());
  };
  const auto from_words = [](const json& words, auto* desc) {
    if (!words.is_array() || words.size() * 4 != sizeof(*desc)) return false;
    const auto raw = words.get<std::vector<uint32_t>>();
    std::memcpy(desc, raw.data(), sizeof(*desc));
    return true;
  };
  const auto resource = [&](const json& index) -> ID3D11Resource* {
    const Copy& copy = frame.copies[index.get<size_t>()];
    if (of_frame) {
      ID3D11Resource* const own = of_frame(copy);
      if (own == nullptr) {
        refuse(std::format("{} ({}) could not be made", copy.id, copy.kind));
      }
      return own;
    }
    if (const auto found = resources->find(copy.id); found != resources->end()) {
      const auto& [made, made_from] = found->second;
      if (!SameBytes(*made_from, copy)) {
        refuse(std::format("two copies of {} with other bytes", copy.id));
      }
      return made;
    }
    if (copy.multisampled) {
      refuse(std::format("{} is multisampled (not copied)", copy.id));
    }
    // Kept across runs (the frame's), restored from its initial copy each run (3.4).
    auto& live = frame.resident[index.get<size_t>()].live;
    if (!live) {
      live = Make(copy, true);
    }
    if (!live) {
      refuse(std::format("{} could not be made", copy.id));
    }
    Restore(frame, live.Get(), &copy);
    (*resources)[copy.id] = {live.Get(), &copy};
    return live.Get();
  };
  const auto stage = [&](const char* key, auto create, auto set_shader, auto shader, auto set_views, auto set_buffers, auto set_buffers1,
                         auto set_samplers) {
    const json& state = host[key];
    if (const int index = state["shader"]; index == -2) {
      refuse(std::format("the {} stage's shader is not in the dump", key));
    } else if (index >= 0) {
      const auto& code = frame.copies[static_cast<size_t>(index)].subresources[0].data;
      if (!keep(std::format("{} shader", key), code_of(code), std::addressof(shader),
                [&](auto** made) {
                  std::span<const uint8_t> made_from = code;
                  if constexpr (std::is_same_v<decltype(made), ID3D11PixelShader**>) {
                    if (made_objects.pixel_code) {
                      made_from = made_objects.pixel_code(code);
                    }
                  }
                  const HRESULT result = (device.Get()->*create)(made_from.data(), made_from.size(), nullptr, made);
                  if constexpr (std::is_same_v<decltype(made), ID3D11PixelShader**>) {
                    if (SUCCEEDED(result) && made_objects.pixel_shader) {
                      made_objects.pixel_shader(*made, code, made_from);
                    }
                  }
                  return result;
                })) {
        refuse(std::format("the {} shader failed", key));
      }
      (context.Get()->*set_shader)(shader.Get(), nullptr, 0);
    }
    for (const auto& item : state["srv"]) {
      D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
      ID3D11Resource* viewed = resource(item[1]);
      ComPtr<ID3D11ShaderResourceView> view;
      if (viewed == nullptr || !from_words(item[2], &desc)
          || !keep(std::format("{} t{}", key, item[0].get<UINT>()), view_of(viewed, item[2]), std::addressof(view),
                   [&](ID3D11ShaderResourceView** made) { return device->CreateShaderResourceView(viewed, &desc, made); })) {
        refuse(std::format("{} t{}: no view", key, item[0].get<UINT>()));
        continue;
      }
      (context.Get()->*set_views)(item[0].get<UINT>(), 1, view.GetAddressOf());
    }
    for (const auto& item : state["cb"]) {
      auto* buffer = static_cast<ID3D11Buffer*>(resource(item[1]));
      const UINT first = item[2];
      const UINT count = item[3];
      // 0 / 4096: bound whole (the D3D11.1 runtime's answer for a plain bind).
      if (first == 0 && count == 4096) {
        (context.Get()->*set_buffers)(item[0].get<UINT>(), 1, &buffer);
      } else {
        (context1.Get()->*set_buffers1)(item[0].get<UINT>(), 1, &buffer, &first, &count);
      }
    }
    for (const auto& item : state["sampler"]) {
      D3D11_SAMPLER_DESC desc = {};
      ComPtr<ID3D11SamplerState> sampler;
      if (!from_words(item[1], &desc)
          || !keep(std::format("{} s{}", key, item[0].get<UINT>()), item[1].dump(), std::addressof(sampler),
                   [&](ID3D11SamplerState** made) { return device->CreateSamplerState(&desc, made); })) {
        refuse(std::format("{} s{}: no sampler", key, item[0].get<UINT>()));
        continue;
      }
      (context.Get()->*set_samplers)(item[0].get<UINT>(), 1, sampler.GetAddressOf());
    }
  };

  // OM.
  const json& om = host["om"];
  if (!om["uav"].empty()) {
    refuse("OM UAVs (not replayed)");
  }
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  for (const auto& item : om["rtv"]) {
    D3D11_RENDER_TARGET_VIEW_DESC desc = {};
    ID3D11Resource* viewed = resource(item[1]);
    ComPtr<ID3D11RenderTargetView> view;
    if (viewed == nullptr || !from_words(item[2], &desc)
        || !keep(std::format("rtv{}", item[0].get<UINT>()), view_of(viewed, item[2]), std::addressof(view),
                 [&](ID3D11RenderTargetView** made) { return device->CreateRenderTargetView(viewed, &desc, made); })) {
      refuse(std::format("rtv{}: no view", item[0].get<UINT>()));
      continue;
    }
    targets[item[0].get<size_t>()] = view.Get();
  }
  ComPtr<ID3D11DepthStencilView> depth_view;
  if (!om["dsv"].is_null()) {
    D3D11_DEPTH_STENCIL_VIEW_DESC desc = {};
    ID3D11Resource* viewed = resource(om["dsv"][0]);
    if (viewed == nullptr || !from_words(om["dsv"][1], &desc)
        || !keep("dsv", view_of(viewed, om["dsv"][1]), std::addressof(depth_view),
                 [&](ID3D11DepthStencilView** made) { return device->CreateDepthStencilView(viewed, &desc, made); })) {
      refuse("dsv: no view");
    }
  }
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_view.Get());
  ComPtr<ID3D11BlendState> blend;
  if (D3D11_BLEND_DESC desc = {};
      !om["blend"].is_null()
      && (!from_words(om["blend"], &desc)
          || !keep("blend", om["blend"].dump(), std::addressof(blend),
                   [&](ID3D11BlendState** made) {
                     if (made_objects.blend_state) {
                       made_objects.blend_state(&desc);
                     }
                     return device->CreateBlendState(&desc, made);
                   }))) {
    refuse("no blend state");
  }
  const auto blend_factor = om["blend_factor"].get<std::array<FLOAT, 4>>();
  context->OMSetBlendState(blend.Get(), blend_factor.data(), om["sample_mask"].get<UINT>());
  ComPtr<ID3D11DepthStencilState> depth_state;
  if (D3D11_DEPTH_STENCIL_DESC desc = {};
      !om["depth_stencil"].is_null()
      && (!from_words(om["depth_stencil"], &desc)
          || !keep("depth_stencil", om["depth_stencil"].dump(), std::addressof(depth_state),
                   [&](ID3D11DepthStencilState** made) { return device->CreateDepthStencilState(&desc, made); }))) {
    refuse("no depth-stencil state");
  }
  context->OMSetDepthStencilState(depth_state.Get(), om["stencil_ref"].get<UINT>());

  // Every stage: its shader, views, constant buffers (with their D3D11.1 ranges) and samplers; the compute stage's UAVs.
  stage("vs", &ID3D11Device::CreateVertexShader, &ID3D11DeviceContext::VSSetShader, ComPtr<ID3D11VertexShader>(), &ID3D11DeviceContext::VSSetShaderResources,
        &ID3D11DeviceContext::VSSetConstantBuffers, &ID3D11DeviceContext1::VSSetConstantBuffers1, &ID3D11DeviceContext::VSSetSamplers);
  stage("hs", &ID3D11Device::CreateHullShader, &ID3D11DeviceContext::HSSetShader, ComPtr<ID3D11HullShader>(), &ID3D11DeviceContext::HSSetShaderResources,
        &ID3D11DeviceContext::HSSetConstantBuffers, &ID3D11DeviceContext1::HSSetConstantBuffers1, &ID3D11DeviceContext::HSSetSamplers);
  stage("ds", &ID3D11Device::CreateDomainShader, &ID3D11DeviceContext::DSSetShader, ComPtr<ID3D11DomainShader>(), &ID3D11DeviceContext::DSSetShaderResources,
        &ID3D11DeviceContext::DSSetConstantBuffers, &ID3D11DeviceContext1::DSSetConstantBuffers1, &ID3D11DeviceContext::DSSetSamplers);
  stage("gs", &ID3D11Device::CreateGeometryShader, &ID3D11DeviceContext::GSSetShader, ComPtr<ID3D11GeometryShader>(),
        &ID3D11DeviceContext::GSSetShaderResources, &ID3D11DeviceContext::GSSetConstantBuffers, &ID3D11DeviceContext1::GSSetConstantBuffers1,
        &ID3D11DeviceContext::GSSetSamplers);
  stage("ps", &ID3D11Device::CreatePixelShader, &ID3D11DeviceContext::PSSetShader, ComPtr<ID3D11PixelShader>(), &ID3D11DeviceContext::PSSetShaderResources,
        &ID3D11DeviceContext::PSSetConstantBuffers, &ID3D11DeviceContext1::PSSetConstantBuffers1, &ID3D11DeviceContext::PSSetSamplers);
  stage("cs", &ID3D11Device::CreateComputeShader, &ID3D11DeviceContext::CSSetShader, ComPtr<ID3D11ComputeShader>(), &ID3D11DeviceContext::CSSetShaderResources,
        &ID3D11DeviceContext::CSSetConstantBuffers, &ID3D11DeviceContext1::CSSetConstantBuffers1, &ID3D11DeviceContext::CSSetSamplers);
  for (const auto& item : host["cs"]["uav"]) {
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
    ID3D11Resource* viewed = resource(item[1]);
    ComPtr<ID3D11UnorderedAccessView> view;
    if (viewed == nullptr || !from_words(item[2], &desc)
        || !keep(std::format("cs u{}", item[0].get<UINT>()), view_of(viewed, item[2]), std::addressof(view),
                 [&](ID3D11UnorderedAccessView** made) { return device->CreateUnorderedAccessView(viewed, &desc, made); })) {
      refuse(std::format("cs u{}: no view", item[0].get<UINT>()));
      continue;
    }
    context->CSSetUnorderedAccessViews(item[0].get<UINT>(), 1, view.GetAddressOf(), nullptr);
  }

  // RS.
  const json& rs = host["rs"];
  std::vector<D3D11_VIEWPORT> viewports;
  for (const auto& item : rs["viewports"]) {
    viewports.push_back({.TopLeftX = item[0], .TopLeftY = item[1], .Width = item[2], .Height = item[3], .MinDepth = item[4], .MaxDepth = item[5]});
  }
  context->RSSetViewports(static_cast<UINT>(viewports.size()), viewports.data());
  std::vector<D3D11_RECT> scissors;
  for (const auto& item : rs["scissors"]) scissors.push_back({.left = item[0], .top = item[1], .right = item[2], .bottom = item[3]});
  context->RSSetScissorRects(static_cast<UINT>(scissors.size()), scissors.data());
  ComPtr<ID3D11RasterizerState> rasterizer;
  if (D3D11_RASTERIZER_DESC desc = {};
      !rs["state"].is_null()
      && (!from_words(rs["state"], &desc)
          || !keep("rasterizer", rs["state"].dump(), std::addressof(rasterizer),
                   [&](ID3D11RasterizerState** made) { return device->CreateRasterizerState(&desc, made); }))) {
    refuse("no rasterizer state");
  }
  context->RSSetState(rasterizer.Get());

  // IA: the layout's elements as ReShade's D3D11 conversion makes them (a step rate: per instance).
  const json& ia = host["ia"];
  if (ia["layout"].is_string()) {
    refuse("its input layout is unknown");
  } else if (ia["layout"].is_array() && host["vs"]["shader"].get<int>() >= 0) {
    std::vector<std::string> semantics;
    for (const auto& element : ia["layout"]) semantics.push_back(element["semantic"]);
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    for (size_t index = 0; index < semantics.size(); ++index) {
      const json& element = ia["layout"][index];
      const UINT step_rate = element["step_rate"];
      elements.push_back({.SemanticName = semantics[index].c_str(), .SemanticIndex = element["index"],
                          .Format = static_cast<DXGI_FORMAT>(element["format"].get<int>()), .InputSlot = element["slot"],
                          .AlignedByteOffset = element["offset"],
                          .InputSlotClass = (step_rate > 0 ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA),
                          .InstanceDataStepRate = step_rate});
    }
    const auto& code = frame.copies[host["vs"]["shader"].get<size_t>()].subresources[0].data;
    ComPtr<ID3D11InputLayout> layout;
    // A vertex shader without inputs (the smoke's, which reads its puffs from buffers) has an empty layout: none is bound.
    if (!elements.empty()
        && !keep("layout", std::format("{} {}", code_of(code), ia["layout"].dump()), std::addressof(layout),
                 [&](ID3D11InputLayout** made) {
                   return device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), made);
                 })) {
      refuse("its input layout could not be made");
    }
    context->IASetInputLayout(layout.Get());
  }
  context->IASetPrimitiveTopology(static_cast<D3D11_PRIMITIVE_TOPOLOGY>(ia["topology"].get<int>()));
  for (const auto& item : ia["vb"]) {
    auto* buffer = static_cast<ID3D11Buffer*>(resource(item[1]));
    const UINT stride = item[2];
    const UINT offset = item[3];
    context->IASetVertexBuffers(item[0].get<UINT>(), 1, &buffer, &stride, &offset);
  }
  if (!ia["ib"].is_null()) {
    context->IASetIndexBuffer(static_cast<ID3D11Buffer*>(resource(ia["ib"][0])), static_cast<DXGI_FORMAT>(ia["ib"][1].get<int>()), ia["ib"][2].get<UINT>());
  }
  if (!of_frame && (host["draw"].is_null() || (host["draw"]["kind"] != "draw" && host["draw"]["kind"] != "indexed"))) {
    refuse("its host command is not a draw");
  }
  return refused;
}

// The host state's resource an event's before `name` is a copy of (the same native id: one object, 3.1); null and `why`
// when the host has none, or other bytes for it, or when any other before of the event shares a native id with a host
// binding: only `name` is unified with the host, so another would be written in one object and compared in another (the
// design's "unify by id" pitfall).
static ID3D11Resource* HostOutput(const Frame& frame, const json& event, const std::string& name, const HostResources& resources, std::string* why) {
  const Copy* copy = Find(frame, event, "before", name);
  const auto found = ((copy == nullptr) ? resources.end() : resources.find(copy->id));
  if (found == resources.end()) {
    *why = name + ": not one of the host's resources";
    return nullptr;
  }
  const auto& [resource, host_copy] = found->second;
  if (!SameBytes(*host_copy, *copy)) {
    *why = name + ": other bytes than the host's copy";
    return nullptr;
  }
  for (const auto& item : event["before"].items()) {
    const std::string& other = item.key();
    const Copy* other_copy = Find(frame, event, "before", other);
    if (other == name || other_copy == nullptr || !resources.contains(other_copy->id)) continue;
    *why = std::format("{} shares {} with a host binding (only {} is unified with the host)", other, other_copy->id, name);
    return nullptr;
  }
  return resource;
}

// A draw callback as command_action's RunCallbacks runs one registration (command_action.hpp:318-590), through the tests'
// ReShade mock (its other calls throw): the callback; on bypass only its finalize callback (:376-378) and no draw; else
// the host draw (what cmd_list->draw reaches, or the game's own call when nothing asks a replay), its post callback, then
// its finalize callback (:584-587). Returns its bypass; `posted`: its post callback ran.
template <typename Data>
static bool RunDraw(const auto& callback, const Data& data, const json& draw, bool* posted) {
  Crumb("setup: the callback");
  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  const auto run = [&](auto arguments) {
    action::CommandContext<decltype(arguments)> command = {.cmd_list = &commands, .arguments = arguments, .callback_data = &data};
    const auto result = callback.template operator()<Data>(command);
    *posted = false;
    if (!result.bypass) {
      twattila::frame_history::DrawAgain(context.Get(), arguments);
      if (result.post_callback != nullptr) {
        result.post_callback(command, result.post_data);
        *posted = true;
      }
    }
    if (result.finalize_callback != nullptr) {
      result.finalize_callback(command, result.post_data);
    }
    return result.bypass;
  };
  if (draw["kind"] == "indexed") {
    return run(action::DrawIndexedArguments{.index_count = draw["index_count"], .instance_count = draw["instance_count"], .first_index = draw["first_index"],
                                            .vertex_offset = draw["vertex_offset"], .first_instance = draw["first_instance"]});
  }
  return run(action::DrawArguments{.vertex_count = draw["vertex_count"], .instance_count = draw["instance_count"], .first_vertex = draw["first_vertex"],
                                   .first_instance = draw["first_instance"]});
}

// Dumps outlive builds: OLD_REPLACEMENT is ssao00's replacement in the add-on of 12-04 (its CRC32), the first AO dumps' host.
static constexpr uint32_t OLD_REPLACEMENT = 0x43FD228F;
// --settings-fault: a control, one float too many before ShaderInjectData's nine gtvb_ fields, which nothing reads any more.
static bool settings_fault = false;

// Attila's AO pass as addon.cpp's AO_DRAWS has it (addon.cpp is the CPU builders' file: the table stays there); the self
// test sets its synthetic pixel shader's CRC (N5, the pre-check's one exemption).
static ao::AmbientOcclusionDraw ao_draw = {.shader_hash = 0xBD389EF1, .bitmask = __ao_bitmask, .upsample = __ao_upsample,
                                           .resolve = __ao_resolve, .denoise = __ao_denoise,
                                           .frame_offset = offsetof(ShaderInjectData, ssao_frame)};

// ao.draw (3.3): the runtime from the event's values, its injection from its ao.settings bytes; its targets at the
// callback's own size (ao_pass.hpp:200-209: kept, not made again) on this device (else it drops them), kept across runs
// and restored (a target without a before dropped: the callback makes it as the dump's frame did).
static Replayed ReplayAoDraw(const Frame& frame, const json& event) {
  const json& host = event["host"];
  const int game_shader = host["ps"]["shader"];
  if (game_shader < 0) return {.why = "no host pixel shader"};
  // ssao00: the game's code (its CRC32, as ReShade hashes it) or the add-on's replacement of it, which the device made
  // and so the dump kept (pass_dump.hpp: a replacement's code). --older: another build's replacement, whose bytes are not known
  // here (the pass draws with its own shader; the event is only ever recorded in ssao00's draw).
  const auto& game_code = frame.copies[static_cast<size_t>(game_shader)].subresources[0].data;
  const uint32_t game_crc = renodx::utils::hash::ComputeCRC32(game_code.data(), game_code.size());
  if (game_crc != ao_draw.shader_hash && game_crc != OLD_REPLACEMENT
      && !std::ranges::equal(game_code, std::span<const uint8_t>(__0xBD389EF1)) && !accept_older) {
    return {.why = "the host's pixel shader is not ssao00 (nor the add-on's replacement of it)"};
  }
  auto settings = Bytes(frame, event, "ao.settings");
  // An older dump's settings stand at this build's places, by their size: 106 floats end before the one pass' nine, 115 and more
  // hold them (118 was one branch's order: refused), --older reads any shorter one. Fields newer than the dump are off (0).
  constexpr size_t KEPT_BYTES = offsetof(ShaderInjectData, gtvb_ratio);
  constexpr size_t LONGER_BYTES = offsetof(ShaderInjectData, ssao_sky);
  static_assert(KEPT_BYTES == 106 * sizeof(float) && LONGER_BYTES == 115 * sizeof(float), "a later field left its place");
  const size_t dumped_bytes = settings.size();
  const bool older = dumped_bytes == KEPT_BYTES || (dumped_bytes >= LONGER_BYTES && dumped_bytes < sizeof(ShaderInjectData))
                     || (accept_older && dumped_bytes != 0 && dumped_bytes < sizeof(ShaderInjectData));
  if ((dumped_bytes != sizeof(ShaderInjectData) && !older) || dumped_bytes == 118 * sizeof(float)) {
    return {.why = std::format("ao.settings is {} bytes, ShaderInjectData {}", dumped_bytes, sizeof(ShaderInjectData))};
  }
  if (settings_fault) settings.insert(settings.begin() + KEPT_BYTES, sizeof(float), uint8_t{0});
  settings.resize(sizeof(ShaderInjectData));
  if (dumped_bytes <= offsetof(ShaderInjectData, units_per_metre)) {
    constexpr float UNITS_PER_METRE = 1.f;  // recorded before the field
    std::memcpy(settings.data() + offsetof(ShaderInjectData, units_per_metre), &UNITS_PER_METRE, sizeof(UNITS_PER_METRE));
  }
  // A dump without ao.noise (before 12-20) has its frame % 64 there, for another noise: this build's code of that frame
  // (ao_pass.hpp Update).
  if (!event["values"].contains("ao.noise") && !settings_fault) {
    const float noise = (Value(event, "ao.temporal") != 0.0) ? static_cast<float>(1u + (Counter(event, "ao.frame") % TILE_TURNS)) : 0.f;
    std::memcpy(settings.data() + offsetof(ShaderInjectData, ssao_frame), &noise, sizeof(noise));
  }
  // --case (3.5): ShaderInjectData's fields the levers and controls use, by name, into the injection's bytes.
  const json* values = CaseOf("ao.draw");
  const std::map<std::string, size_t> fields = {{"ssao_directions", offsetof(ShaderInjectData, ssao_directions)},
                                                {"ssao_quality", offsetof(ShaderInjectData, ssao_quality)},
                                                {"ssao_radius", offsetof(ShaderInjectData, ssao_radius)},
                                                {"ssao_exact_depth", offsetof(ShaderInjectData, ssao_exact_depth)},
                                                {"ssao_auto_thickness", offsetof(ShaderInjectData, ssao_auto_thickness)},
                                                {"ssao_resolution", offsetof(ShaderInjectData, ssao_resolution)},
                                                {"ssao_temporal", offsetof(ShaderInjectData, ssao_temporal)},
                                                {"ssao_denoise", offsetof(ShaderInjectData, ssao_denoise)}};
  const json no_values = json::object();
  for (const auto& [key, value] : (values == nullptr ? no_values : *values).items()) {
    const auto field = fields.find(key);
    if (field == fields.end()) return {.why = std::format("case ao.{}: not a key", key)};
    const float number = value.get<float>();
    std::memcpy(settings.data() + field->second, &number, sizeof(number));
  }
  const auto case_value = [&](const char* key) { return (values != nullptr && values->contains(key)) ? std::optional<float>(values->at(key).get<float>()) : std::nullopt; };
  HostResources resources;
  if (auto why = BindHost(frame, event, &resources); !why.empty()) return {.why = std::move(why)};
  std::string why;
  ID3D11Resource* target = HostOutput(frame, event, "ao.target", resources, &why);
  if (target == nullptr) return {.why = why};
  D3D11_TEXTURE2D_DESC target_desc = {};
  static_cast<ID3D11Texture2D*>(target)->GetDesc(&target_desc);

  twattila::frame_history::effect_share.store(static_cast<float>(Value(event, "frame_history.effect_share", 1.0)));
  twattila::frame_history::render_width.store(static_cast<uint32_t>(Value(event, "frame_history.render_width")));
  twattila::frame_history::render_height.store(static_cast<uint32_t>(Value(event, "frame_history.render_height")));
  auto& runtime = ao::internal::runtime;
  runtime.bitmask = true;
  runtime.temporal = Value(event, "ao.temporal") != 0.0;
  runtime.denoise = Value(event, "ao.denoise") != 0.0;
  runtime.scale = static_cast<float>(Value(event, "ao.scale", 1.0));
  // The branch keys set the runtime fields the C++ reads too (M4), by Update's rules (ao_pass.hpp:379-392).
  if (const auto value = case_value("ssao_resolution")) {
    runtime.scale = ao::ResolutionScale(*value);
    // The shader's scale too (the add-on writes both: twattila/addon.cpp's ssao_scale).
    std::memcpy(settings.data() + offsetof(ShaderInjectData, ssao_scale), &runtime.scale, sizeof(runtime.scale));
  }
  if (const auto value = case_value("ssao_temporal")) {
    runtime.temporal = *value != 0.f;
  }
  if (const auto value = case_value("ssao_denoise")) {
    runtime.denoise = *value != 0.f;
  }
  // Update's rule from the rows and the noise's code (the shader's own, bitmask_ssao.hlsli), not from the two passes: white
  // noise (a code below 0: Ray Reconstruction at Full) goes straight into the game's target with the rows on.
  ShaderInjectData rows = {};
  std::memcpy(&rows, settings.data(), sizeof(rows));
  runtime.temporal_row = rows.ssao_temporal != 0.f;
  runtime.denoise_row = rows.ssao_denoise != 0.f;
  runtime.noise = rows.ssao_frame;
  runtime.own_targets = rows.ssao_frame >= 0.f && (runtime.scale > 1.f || runtime.temporal_row || runtime.denoise_row);
  // Another scale's targets are new ones (cleared): the dump's befores of them unused.
  const bool new_targets = runtime.scale != static_cast<float>(Value(event, "ao.scale", 1.0));
  // A chain's second run: the frame one on, the objects and counters as the first run left them (3.5).
  runtime.frame = Counter(event, "ao.frame") + chain_run;
  if (chain_run == 0) {
    runtime.drawn_frame = Counter(event, "ao.drawn_frame");
    // Older dumps have no resolve's frame: the last draw's (the resolve ran in it while the row was on).
    runtime.resolved_frame = event["values"].value("ao.resolved_frame", runtime.drawn_frame);
    // Nor its 3D size: this frame's.
    const auto render_size = twattila::frame_history::RenderSize(target_desc.Width, target_desc.Height);
    runtime.resolved_size = {event["values"].value("ao.resolved_width", render_size[0]), event["values"].value("ao.resolved_height", render_size[1])};
    // Older dumps: this scale, no known cameras (the history's kind then from b0 / b10, as they had it).
    runtime.resolved_scale = event["values"].value("ao.resolved_scale", runtime.scale);
    runtime.known_frame = event["values"].value("ao.known_frame", UINT64_MAX);
  }
  runtime.settings = settings.data();
  runtime.settings_size = static_cast<UINT>(settings.size());
  // BeginPass's (dumps from before 12-25 below 100 % have these textures at the target's size: their content does not fit).
  const auto ao_size = twattila::frame_history::RenderSize(target_desc.Width, target_desc.Height);
  const auto width = static_cast<UINT>(std::ceil(ao_size[0] / runtime.scale));
  const auto height = static_cast<UINT>(std::ceil(ao_size[1] / runtime.scale));
  const auto history_index = static_cast<size_t>(Value(event, "ao.history_index"));
  auto& objects = runtime.objects;
  if (objects.device != device || objects.width != width || objects.height != height) {
    runtime.objects = {.device = device, .width = width, .height = height, .main_size = {width, height}};
  }
  if (chain_run == 0) {
    objects.history_index = history_index;
    const auto own_target = [&](const char* name, twattila::frame_history::Target* made) {
      const Copy* copy = Find(frame, event, "before", name);
      D3D11_TEXTURE2D_DESC desc = {};
      if (made->texture) {
        made->texture->GetDesc(&desc);
      }
      if (copy == nullptr) {
        *made = {};
        return;
      }
      const auto format = static_cast<DXGI_FORMAT>(copy->desc["Format"].get<int>());
      if (desc.Format != format && !twattila::frame_history::MakeTarget(device.Get(), width, height, format, made)) return;
      if (!new_targets) {
        Restore(frame, made->texture.Get(), copy);
      }
    };
    own_target("ao.raw", &objects.raw);
    own_target("ao.history_0", &objects.history[0]);
    own_target("ao.history_1", &objects.history[1]);
    own_target("ao.denoised", &objects.denoised);
    // The previous camera: kept while its size is the before's (KeepCamera makes it again at another), else made from it.
    if (const Copy* copy = Find(frame, event, "before", "ao.previous_camera"); copy == nullptr) {
      objects.previous_camera.Reset();
    } else if (D3D11_BUFFER_DESC desc = {}; objects.previous_camera && (objects.previous_camera->GetDesc(&desc), desc.ByteWidth == copy->desc["ByteWidth"].get<UINT>())) {
      Restore(frame, objects.previous_camera.Get(), copy);
    } else {
      Make(*copy).As(&objects.previous_camera);
    }
    const std::unique_lock levels_lock(twattila::depth_levels::internal::runtime.mutex);
    Restore(frame, twattila::depth_levels::internal::runtime.objects.texture.Get(), Find(frame, event, "before", "ao.levels"));
  }

  // The settings are fed, an older dump's in this build's places: held to the dump's own bytes, the callback would leave the
  // draw to the host's shader. No bytes to check.
  Expect(frame, event, {});
  bool posted = false;
  const uint64_t drawn_before = runtime.drawn_frame;
  const size_t history_before = objects.history_index;
  Stamp(0);
  RunDraw(ao::OnAmbientOcclusionDraw, ao_draw, host["draw"], &posted);
  Stamp(1);
  dump::internal::checking.store(false);
  runtime.settings = nullptr;
  Replayed out = {.replayed = true, .mismatches = dump::internal::state.mismatches};
  out.outputs = {{"ao.target", target},
                 {"ao.levels", twattila::depth_levels::internal::runtime.objects.texture.Get()},
                 {"ao.raw", objects.raw.texture.Get()},
                 {"ao.history_0", objects.history[0].texture.Get()},
                 {"ao.history_1", objects.history[1].texture.Get()},
                 {"ao.denoised", objects.denoised.texture.Get()},
                 {"ao.previous_camera", objects.previous_camera.Get()}};
  // KeepCamera's copy of this frame's camera (host PS b0); it runs with Temporal Smoothing only (ao_pass.hpp:340), else
  // the camera stays its before, the dump's after.
  for (const auto& item : host["ps"]["cb"]) {
    if (runtime.temporal && item[0] == ao::internal::CAMERA_SLOT) {
      out.against_host["ao.previous_camera"] = &frame.copies[item[1].get<size_t>()];
    }
  }
  const bool resolved = runtime.temporal && drawn_before != runtime.frame;
  out.checks = {{"post returned", posted},
                {"drawn_frame == frame", runtime.drawn_frame == runtime.frame},
                {"history_index flipped", objects.history_index == (resolved ? (history_before ^ 1) : history_before)}};
  out.branch = std::format("scale {:.3f} own_targets {:d} temporal {:d} denoise {:d}{}", runtime.scale, runtime.own_targets, runtime.temporal, runtime.denoise,
                           new_targets ? " | history: new targets" : "");
  if (case_value("ssao_resolution") && (objects.width != width || objects.height != height)) {
    out.unreached.emplace_back("case ao.ssao_resolution: branch not reached");
  }
  if (const auto value = case_value("ssao_temporal")) {
    out.branch_passes.push_back({.key = "ao.ssao_temporal", .pass = "ao_resolve", .on = *value != 0.f});
  }
  if (const auto value = case_value("ssao_denoise")) {
    out.branch_passes.push_back({.key = "ao.ssao_denoise", .pass = "ao_denoise", .on = *value != 0.f});
  }
  out.expected_passes = {"depth_levels"};
  if (runtime.own_targets) {
    out.expected_passes.push_back("ao_bitmask");
    if (runtime.denoise) {
      out.expected_passes.push_back("ao_denoise");
    }
    if (resolved) {
      out.expected_passes.push_back("ao_resolve");
    }
  }
  return out;
}

// bounce.sun_draw (3.3): its runtime from bounce.constants' bytes and the event's values, its objects from the
// callback's own Prepare (the arguments it passes, light_bounce.hpp:475) and filled; the frame's render size from its
// sss.compute values (MainViewport reads them).
static Replayed ReplayBounce(const Frame& frame, const json& event) {
  const auto constants = Bytes(frame, event, "bounce.constants");
  // A recording from before a LightBounceConstants change (ag_1204: 80 -> 96 bytes) is refused here, before any byte of
  // it is read as this build's layout: re-capture it.
  const auto size_changed = [](const char* field, size_t size) {
    return std::format("constant buffer size changed: {} recorded {} bytes, this build's LightBounceConstants {} (re-capture)",
                       field, size, sizeof(LightBounceConstants));
  };
  LightBounceConstants settings = {};
  if (!ReadSettings(constants, &settings)) return {.why = size_changed("bounce.constants", constants.size())};
  if (settings.units_per_metre == 0.f) settings.units_per_metre = 1.f;  // recorded before the field
  const float dumped_scale = settings.scale;
  // --case (3.5): LightBounceConstants' fields by name, and the runtime's branch keys denoise / apply_per_pixel (M4).
  const json* values = CaseOf("bounce.sun_draw");
  const std::map<std::string, float*> fields = {
      {"strength", &settings.strength},         {"radius", &settings.radius},
      {"thickness", &settings.thickness},       {"steps", &settings.steps},
      {"slices", &settings.slices},             {"scale", &settings.scale},
      {"history", &settings.history},           {"frame", &settings.frame},
      {"bounces", &settings.bounces},           {"checkerboard", &settings.checkerboard},
      {"backface", &settings.backface},         {"auto_thickness", &settings.auto_thickness},
      {"region_width", &settings.region_width}, {"region_height", &settings.region_height},
      {"level0_width", &settings.level0_width}, {"diffuse_rule", &settings.diffuse_rule},
      {"texel_centre", &settings.texel_centre}, {"directional", &settings.directional},
      {"directional_form", &settings.directional_form}, {"transport", &settings.transport},
      {"diffuse_light", &settings.diffuse_light}, {"sun_direction_first", &settings.sun_direction_first},
      {"units_per_metre", &settings.units_per_metre}};
  const json no_values = json::object();
  for (const auto& [key, value] : (values == nullptr ? no_values : *values).items()) {
    if (const auto field = fields.find(key); field != fields.end()) {
      *field->second = value.get<float>();
    } else if (key != "denoise" && key != "apply_per_pixel") {
      return {.why = std::format("case bounce.{}: not a key", key)};
    }
  }
  const auto case_value = [&](const char* key) { return (values != nullptr && values->contains(key)) ? std::optional<float>(values->at(key).get<float>()) : std::nullopt; };
  // Rays traced it where its texel_centre is scale / 2: the replay has none (2.2, N8). A sun draw that traced nothing
  // (not the frame's first standard one) has no trace constants.
  if (const auto trace_constants = Bytes(frame, event, "bounce.constants_trace"); !trace_constants.empty()) {
    LightBounceConstants traced = {};
    if (!ReadSettings(trace_constants, &traced)) return {.why = size_changed("bounce.constants_trace", trace_constants.size())};
    if (traced.texel_centre != 0.f) return {.why = "the rays traced it (constants_trace's texel_centre)"};
  }
  // Directional Light Bounce after a frame the rays traced: the prepare took the top-left's normal, the replay takes the block's.
  if (const auto prepare_constants = Bytes(frame, event, "bounce.constants_prepare");
      Value(event, "bounce.directional") != 0.0 && prepare_constants.size() == sizeof(LightBounceConstants)) {
    LightBounceConstants prepared = {};
    std::memcpy(&prepared, prepare_constants.data(), sizeof(prepared));
    if (prepared.directional == 0.f) return {.why = "Directional, the rays traced the frame before"};
  }
  // A held frame's draw (rt_core TraceLightBounce `held`): it shows the last frame's bounce, from rays.
  const uint64_t held_frame = event["values"].value("bounce.held_frame", UINT64_MAX);
  if (held_frame == Counter(event, "bounce.frame")) return {.why = "a held frame's draw: the replay has no rays"};
  for (const char* name : {"bounce.redrawn_motion", "bounce.drawn_motion", "bounce.drawn_motion_depth"}) {
    if (Find(frame, event, "before", name) != nullptr) return {.why = std::format("{}: the replay gives the bounce no motion of its own", name)};
  }
  if (Value(event, "bounce.shares_mask") != 0.0) return {.why = "bounce.shares_mask: the replay has no march before the draw"};
  const json& rtv = event["host"]["om"]["rtv"];
  if (rtv.empty() || rtv[0][0] != 0) return {.why = "no host render target 0"};
  HostResources resources;
  if (auto why = BindHost(frame, event, &resources); !why.empty()) return {.why = std::move(why)};
  std::string why;
  ID3D11Resource* light = HostOutput(frame, event, "bounce.light", resources, &why);
  if (light == nullptr) return {.why = why};
  D3D11_TEXTURE2D_DESC light_desc = {};
  static_cast<ID3D11Texture2D*>(light)->GetDesc(&light_desc);
  if (light_desc.SampleDesc.Count != 1) return {.why = "a multisampled light"};

  const json* compute = FindEvent(frame, "sss.compute");
  twattila::frame_history::render_width.store(static_cast<uint32_t>((compute == nullptr) ? 0.0 : Value(*compute, "frame_history.render_width")));
  twattila::frame_history::render_height.store(static_cast<uint32_t>((compute == nullptr) ? 0.0 : Value(*compute, "frame_history.render_height")));
  twattila::frame_history::effect_share.store(static_cast<float>((compute == nullptr) ? 1.0 : Value(*compute, "frame_history.effect_share", 1.0)));
  twattila::frame_history::tonemapped.store(false);
  auto& runtime = bounce::internal::runtime;
  runtime.settings = settings;
  // A chain's second run: the frame one on, the objects and counters as the first run left them (3.5).
  runtime.frame = Counter(event, "bounce.frame") + chain_run;
  runtime.display_width = light_desc.Width;
  runtime.display_height = light_desc.Height;
  runtime.apply_per_pixel = Value(event, "bounce.apply_per_pixel") != 0.0;
  runtime.denoise = Value(event, "bounce.denoise") != 0.0;
  runtime.directional = Value(event, "bounce.directional") != 0.0;
  Replayed out = {.replayed = true};
  if (const auto value = case_value("apply_per_pixel")) {
    runtime.apply_per_pixel = *value != 0.f;
  }
  if (const auto value = case_value("denoise")) {
    runtime.denoise = *value != 0.f;
  }
  if (const auto value = case_value("directional")) {
    runtime.directional = *value != 0.f && bounce::internal::DIRECTIONAL_BUILT;
    if (*value != 0.f && !bounce::internal::DIRECTIONAL_BUILT) {
      out.unreached.emplace_back("case bounce.directional: not built");
    }
  }
  // Another scale's or Directional's objects are new ones (Prepare: cleared, history zero): the dump's befores unused.
  const bool new_targets = settings.scale != dumped_scale || runtime.directional != (Value(event, "bounce.directional") != 0.0);
  // Its objects kept across runs (Prepare makes them again for another light, scale or device), restored below.
  // RTV 0's desc words: its format first.
  const auto light_view_format = static_cast<DXGI_FORMAT>(rtv[0][2][0].get<int>());
  if (!bounce::internal::Prepare(context.Get(), device.Get(), light_desc, light_view_format, static_cast<UINT>(settings.scale), runtime.directional, {})) {
    return {.why = "Prepare failed"};
  }
  auto& objects = runtime.objects;
  if (!objects.denoised.texture) {
    // As the frame's own pass makes it where the Denoiser draws: here for every event, to be restored and compared.
    D3D11_TEXTURE2D_DESC traced = {};
    objects.traced.texture->GetDesc(&traced);
    if (!twattila::frame_history::MakeTarget(device.Get(), traced.Width, traced.Height, traced.Format, &objects.denoised)) {
      return {.why = "no Denoiser's target"};
    }
  }
  if (chain_run == 0) {
    objects.uploaded = {};
    // The previous camera as ao.draw's (kept while its size is the before's).
    if (const Copy* copy = Find(frame, event, "before", "bounce.previous_camera"); copy == nullptr) {
      objects.previous_camera.Reset();
    } else if (D3D11_BUFFER_DESC desc = {}; !objects.previous_camera || (objects.previous_camera->GetDesc(&desc), desc.ByteWidth != copy->desc["ByteWidth"].get<UINT>())) {
      Make(*copy).As(&objects.previous_camera);
    }
    objects.traced_frame = Counter(event, "bounce.traced_frame");
    objects.held_frame = held_frame;
    objects.history_index = static_cast<size_t>(Value(event, "bounce.history_index"));
    objects.sh_traced = Value(event, "bounce.sh_traced") != 0.0;
    objects.texel_centre = case_value("texel_centre").value_or(static_cast<float>(Value(event, "bounce.texel_centre")));
  }
  out.outputs = {{"bounce.light", light},
                 {"bounce.light_copy", objects.light_copy.Get()},
                 {"bounce.prepared_light", objects.prepared_light.texture.Get()},
                 {"bounce.prepared_geometry", objects.prepared_geometry.texture.Get()},
                 {"bounce.traced", objects.traced.texture.Get()},
                 {"bounce.history_0", objects.history[0].texture.Get()},
                 {"bounce.history_1", objects.history[1].texture.Get()},
                 {"bounce.denoised", objects.denoised.texture.Get()}};
  if (bounce::internal::SHORT_HISTORY_BUILT) {
    // As the frame's first standard sun draw makes them where a history is kept: here before their restore.
    if (settings.history > 0.f && !bounce::internal::HasShortHistory(context.Get(), &objects)) return {.why = "no short history"};
    out.outputs.insert(out.outputs.end(), {{"bounce.fast_now", objects.fast_now.texture.Get()},
                                           {"bounce.fast_kept", objects.fast_kept.texture.Get()},
                                           {"bounce.fast_now_sh_direction", objects.fast_now_sh.direction.texture.Get()},
                                           {"bounce.fast_now_sh_zonal", objects.fast_now_sh.zonal.texture.Get()},
                                           {"bounce.fast_kept_sh_direction", objects.fast_kept_sh.direction.texture.Get()},
                                           {"bounce.fast_kept_sh_zonal", objects.fast_kept_sh.zonal.texture.Get()}});
    std::erase_if(out.outputs, [](const auto& output) { return output.second == nullptr; });
  } else {
    out.outputs.insert(out.outputs.end(), {{"bounce.history_frames_0", objects.history_frames[0].texture.Get()},
                                           {"bounce.history_frames_1", objects.history_frames[1].texture.Get()}});
  }
  if (bounce::internal::OWN_MOTION_BUILT) {
    out.outputs.insert(out.outputs.end(), {{"bounce.history_surfaces_0", objects.history_surfaces[0].texture.Get()},
                                           {"bounce.history_surfaces_1", objects.history_surfaces[1].texture.Get()}});
  }
  // Directional Light Bounce's set (3.5, SHOULD 4: restored and compared as the others; Prepare made it, as in game).
  if (objects.directional) {
    out.outputs.insert(out.outputs.end(), {{"bounce.traced_sh_direction", objects.traced_sh.direction.texture.Get()},
                                           {"bounce.traced_sh_zonal", objects.traced_sh.zonal.texture.Get()},
                                           {"bounce.history_sh_0_direction", objects.history_sh[0].direction.texture.Get()},
                                           {"bounce.history_sh_0_zonal", objects.history_sh[0].zonal.texture.Get()},
                                           {"bounce.history_sh_1_direction", objects.history_sh[1].direction.texture.Get()},
                                           {"bounce.history_sh_1_zonal", objects.history_sh[1].zonal.texture.Get()},
                                           {"bounce.denoised_sh_direction", objects.denoised_sh.direction.texture.Get()},
                                           {"bounce.denoised_sh_zonal", objects.denoised_sh.zonal.texture.Get()}});
  }
  // Last: KeepCamera may make it again (set after the callback).
  out.outputs.emplace_back("bounce.previous_camera", objects.previous_camera.Get());
  // The light is the host's (restored there).
  for (size_t index = 1; index < out.outputs.size() && chain_run == 0 && !new_targets; ++index) {
    Restore(frame, out.outputs[index].second, Find(frame, event, "before", out.outputs[index].first));
  }

  Expect(frame, event, {"bounce.constants", "bounce.constants_prepare", "bounce.constants_trace"});
  const bounce::SunDraw sun_draw = {.standard = Value(event, "bounce.standard") != 0.0,
                                    .gbuffer_slot = static_cast<UINT>(Value(event, "bounce.gbuffer_slot")),
                                    .camera_slot = static_cast<UINT>(Value(event, "bounce.camera_slot")),
                                    .diffuse_rule = settings.diffuse_rule};
  bool posted = false;
  const uint64_t traced_before = objects.traced_frame;
  Stamp(0);
  const bool bypass = RunDraw(bounce::OnSunDraw, sun_draw, event["host"]["draw"], &posted);
  Stamp(1);
  dump::internal::checking.store(false);
  out.mismatches = dump::internal::state.mismatches;
  out.outputs.back().second = objects.previous_camera.Get();  // KeepCamera's (made again when the camera's size differs)
  out.checks = {{"bypass returned", bypass}, {"traced_frame == frame", objects.traced_frame == runtime.frame}};
  // Its passes' names (light_bounce.hpp:588-762; the *_sh ones with Directional Light Bounce, single-sampled here).
  const std::string sh = (objects.directional ? "_sh" : "");
  if (sun_draw.standard && traced_before != runtime.frame) {
    out.expected_passes = {"light_bounce_light_copy", "light_bounce_prepare" + sh, "light_bounce_levels", "light_bounce_trace" + sh,
                           "light_bounce_resolve" + sh};
    if (bounce::internal::SHORT_HISTORY_BUILT && settings.history > 0.f) {
      out.expected_passes.insert(out.expected_passes.end() - 1, "light_bounce_fast" + sh);
    }
    if (bounce::internal::PLANES_BUILT) {
      out.expected_passes.insert(out.expected_passes.begin() + 2, "light_bounce_planes");
    }
    if (runtime.denoise) {
      out.expected_passes.push_back("light_bounce_denoise" + sh);
    }
  }
  out.expected_passes.push_back("light_bounce_apply" + sh);
  out.branch = std::format("scale {} denoise {:d} directional {:d} apply_per_pixel {:d}{}", objects.bounce_scale, runtime.denoise, objects.directional,
                           runtime.apply_per_pixel, new_targets ? " | history: new targets" : "");
  if (case_value("scale") && objects.bounce_scale != static_cast<UINT>(settings.scale)) {
    out.unreached.emplace_back("case bounce.scale: branch not reached");
  }
  for (const auto& [key, pass] : {std::pair{"denoise", "light_bounce_denoise"}, std::pair{"directional", "_sh"},
                                  std::pair{"apply_per_pixel", "light_bounce_apply_ms_pixel"}}) {
    if (const auto value = case_value(key)) {
      out.branch_passes.push_back({.key = std::format("bounce.{}", key), .pass = pass, .on = *value != 0.f});
    }
  }
  return out;
}

// sss.lights (3.3; OnLightDraw takes the native context): the march's settings and objects from the event's own bytes and
// befores (objects.uploaded from sss.settings' before: what sss.compute's upload left, which the light-mode steps read);
// call 1 at this frame makes the module's buffers and does not march, then the befores are filled and call 2 marches last
// frame's records (the first light_draws rows of sss.lights_draws) from the copies its `current` flipped from.
static Replayed ReplayLights(const Frame& frame, const json& event, Kept* kept) {
  if (FindEvent(frame, "sss.compute") == nullptr) return {.why = "no sss.compute event in the frame"};
  if (frame.manifest["pointer_bits"] != sizeof(void*) * 8) return {.why = "dumped by another pointer size"};
  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  auto& own = objects.lights;
  const auto settings_bytes = Bytes(frame, event, "sss.settings_cpu");
  const auto extended_bytes = Bytes(frame, event, "sss.uploaded_extended");
  const auto light_settings_bytes = Bytes(frame, event, "sss.lights_settings");
  const auto draws_bytes = Bytes(frame, event, "sss.lights_draws");
  const Copy* uploaded = Find(frame, event, "before", "sss.settings");
  const Copy* depth = Find(frame, event, "before", "sss.depth");
  sss::Settings settings = {};
  if (!ReadSettings(settings_bytes, &settings) || extended_bytes.size() != sizeof(sss::internal::ExtendedSettings)
      || light_settings_bytes.size() != sizeof(sss::internal::ExtendedSettings) || uploaded == nullptr || depth == nullptr
      || uploaded->subresources[0].data.size() != sizeof(sss::internal::ShaderSettings)) {
    return {.why = "its settings' sizes are not this build's (or no depth)"};
  }
  sss::internal::ExtendedSettings light_settings = {};
  std::memcpy(&light_settings, light_settings_bytes.data(), sizeof(light_settings));
  if (draws_bytes.size() < size_t{light_settings.light_draws} * 16) return {.why = "sss.lights_draws holds fewer records than light_draws"};
  runtime.settings = settings;
  if (const auto unknown = ApplySettings(CaseOf("sss.lights"), &runtime.settings); !unknown.empty()) return {.why = "case lights." + unknown + ": not a key"};
  if (!sss::internal::Prepare(device.Get(), depth->desc["Width"], depth->desc["Height"])) return {.why = "Prepare failed"};
  runtime.frame = Counter(event, "sss.frame");
  runtime.computed_frame = runtime.frame;
  std::memcpy(&objects.uploaded_extended, extended_bytes.data(), sizeof(objects.uploaded_extended));
  std::memcpy(&objects.uploaded, uploaded->subresources[0].data.data(), sizeof(objects.uploaded));
  // The banners' depth: made from its before when sss.compute's replay didn't make it (--only sss.lights, M3), then
  // restored below with the other inputs.
  if (Find(frame, event, "before", "sss.thin") == nullptr) {
    objects.thin_texture.Reset();
    objects.thin_srv.Reset();
  } else if (!objects.thin_texture) {
    OwnTexture(frame, event, "sss.thin", std::addressof(objects.thin_texture), std::addressof(objects.thin_srv), DXGI_FORMAT_UNKNOWN);
  }
  own.camera.Reset();
  if (const Copy* copy = Find(frame, event, "before", "sss.lights_camera"); copy != nullptr) {
    Make(*copy).As(&own.camera);
  }
  own.frame = runtime.frame;
  lights::OnLightDraw(context.Get(), {});
  if (!own.shader) return {.why = "its buffers were not made"};
  if (!own.mask_uav && !sss::internal::MakeTexture(device.Get(), objects.width, objects.height, DXGI_FORMAT_R32_UINT, &own.mask_uav, &own.mask_srv)) {
    return {.why = "no mask"};
  }
  const auto current = static_cast<size_t>(Value(event, "sss.lights_current"));
  const size_t last = 1 - current;
  own.current = last;
  own.frame = runtime.frame - 1;
  own.records[last].resize(light_settings.light_draws);
  std::memcpy(own.records[last].data(), draws_bytes.data(), own.records[last].size() * 16);
  own.bytes[last] = static_cast<UINT>(Value(event, "sss.lights_last_bytes"));
  // Last frame's copy at the dump's size (512 KB before R-1678): the fill below needs the same.
  if (const Copy* copy = Find(frame, event, "before", "sss.lights_instances"); copy != nullptr) {
    own.instances[last].Reset();
    own.instances_srv[last].Reset();
    if (const auto made = Make(*copy); made) made.As(&own.instances[last]);
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
                                                  .BufferEx = {.NumElements = copy->desc["ByteWidth"].get<UINT>() / 4, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW}};
    if (!own.instances[last]
        || FAILED(device->CreateShaderResourceView(own.instances[last].Get(), &view, own.instances_srv[last].GetAddressOf()))) {
      return {.why = "sss.lights_instances was not made"};
    }
  }
  // R-817 L1's light_cull reads earlier frames' CPU state a new process (--only) lacks: whether last frame's copy holds
  // every light draw's instances and the sun draw's MSAA (sss.compute's). A dump without the first: false (L1 off).
  own.complete[last] = Value(event, "sss.lights_last_complete") != 0.0;
  own.msaa = Value(*FindEvent(frame, "sss.compute"), "sss.msaa") != 0.0;
  own.uploaded_settings = {};
  const Outputs inputs = {{"sss.lights_instances", own.instances[last].Get()}, {"sss.lights_camera", own.camera.Get()},
                          {"sss.settings", objects.settings.Get()},           {"sss.depth", Of(objects.depth_srv.Get())},
                          {"sss.parameters", objects.parameters.Get()},       {"sss.thin", objects.thin_texture.Get()}};
  Replayed out = {.replayed = true};
  out.outputs = {{"sss.lights_dispatches", own.dispatches.Get()}, {"sss.lights_coordinates", own.coordinates.Get()},
                 {"sss.lights_arguments", own.arguments.Get()},   {"sss.lights_list", own.list.Get()},
                 {"sss.lights_constants", own.constants.Get()},   {"sss.lights_mask", Of(own.mask_srv.Get())}};
  for (const Outputs* list : {&inputs, static_cast<const Outputs*>(&out.outputs)}) {
    for (const auto& [name, resource] : *list) Restore(frame, resource, Find(frame, event, "before", name));
  }
  Expect(frame, event, {"sss.lights_draws", "sss.lights_settings"});
  Stamp(0);
  lights::OnLightDraw(context.Get(), {});
  Stamp(1);
  dump::internal::checking.store(false);
  out.mismatches = dump::internal::state.mismatches;
  out.checks = {{"lights.marched", own.marched}};
  out.expected_passes = {"sss_lights", "sss_lights_clear",
                         sss::internal::EXTENDED_NAMES[sss::internal::ExtendedVariant(runtime.settings.auto_thickness, false)]};
  return out;
}

static Replayed Replay(const Frame& frame, const json& event, Kept* kept, bool with_race_map) {
  const std::string name = event["name"];
  if (name == "sss.compute") return ReplaySss(frame, event, kept, with_race_map);
  if (name == "ssr.build") return ReplaySsrBuild(frame, event, kept);
  if (name == "ssr.resolve") return ReplaySsrResolve(frame, event, kept);
  if (name == "ao_filter.filter") return ReplayAoFilter(frame, event, kept);
  if (name == "smoke.map") return {.why = "not replayed: its list's order differs run to run (an input, out of H0)"};
  if (std::ranges::find(DRAW_HOSTED, name) == DRAW_HOSTED.end()) return {.why = "not replayed yet"};
  // A draw-hosted event's own passes by name (its OwnPass marks): Time Each Pass driven in this process, a timed frame of
  // one GAME command (the host) with stamps enough for an event's marks (6.2; the replay's tie to pass_timing.hpp's
  // internal layout, as to the modules'). A mock call that throws leaves the device's state unknown (3.2).
  auto& timing = twattila::pass_timing::internal::state;
  {
    const std::lock_guard lock(timing.mutex);
    for (D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_TIMESTAMP}; own_stamps.size() < 64;) {
      device->CreateQuery(&desc, own_stamps.emplace_back().GetAddressOf());
    }
    timing.stamps = own_stamps;
    timing.commands = {{.kind = "host"}};
    timing.own_open = false;
    timing.unstamped = 0;
    timing.phase = twattila::pass_timing::internal::Phase::TIMING;
    timing.in_frame.store(true);
  }
  if (crumbs) {
    const std::string label = std::format("{}#{}", name, event["index"].get<int>());
    crumb_trail = {.event = label, .pass = "setup: start", .run = ++crumb_runs[label], .since = std::chrono::steady_clock::now()};
  }
  Replayed out;
  try {
    if (name == "ao.draw") {
      out = ReplayAoDraw(frame, event);
    } else if (name == "bounce.sun_draw") {
      out = ReplayBounce(frame, event);
    } else {
      out = ReplayLights(frame, event, kept);
    }
  } catch (const std::runtime_error& error) {
    dump::internal::checking.store(false);
    out = {.why = std::format("mock threw: {}", error.what()), .threw = true};
  }
  if (crumbs) {
    Crumb("");
    crumb_trail.event.clear();
  }
  {
    const std::lock_guard lock(timing.mutex);
    timing.in_frame.store(false);
    timing.phase = twattila::pass_timing::internal::Phase::IDLE;
    for (const auto& command : timing.commands) {
      const bool own = command.role == twattila::pass_timing::internal::Role::OWN;
      if (own) {
        out.passes.emplace_back(command.kind);
      }
      out.segments.emplace_back(own ? command.kind : "host");
    }
    out.unstamped = timing.unstamped != 0;
    for (const auto& [key, pass, on] : out.branch_passes) {
      if (std::ranges::any_of(out.passes, [&](const std::string& run) { return run.find(pass) != std::string::npos; }) != on) {
        out.unreached.push_back(std::format("case {}: branch not reached", key));
      }
    }
    timing.commands.clear();
    timing.stamps.clear();
  }
  // Nothing of the host's state reaches the next event.
  context->ClearState();
  return out;
}

// sss.soft's pixels that read a penumbra race pixel, for a replay whose soft read its own penumbra (soft_reach_radius),
// its occlusion the dump's (injected). Bend's penumbra race pixels (two writers of one dispatch, R-621: double-written
// pixels until AB's one writer a pixel lands) hold either writer's value, so there alone a soft value may differ run to
// run; every other pixel stays byte for byte. The mask is exact (the shader's own taps), not a tolerance: once R-621 lands
// the race set is empty and so is this. As a RaceResult whose marked pixels count as overflowed (Raced: skipped by
// Compare and PrintDifferences); none without a race map (every byte then judged).
// The PCSS form (SOFT_READS_SUN, sss_soft_pcss.cs_5_0.hlsl): its 36 search taps lie in the light's view on the receiver's
// plane (sss_soft.hlsli), so the race map's reach probe (sss_soft_reach: the shipped pass reading a mark beside each
// penumbra read) runs the pass's own steps on the replay's inputs (the module's views, constants and the camera and sun
// the replay bound) with the race pixels marked, and marks each pixel whose taps read one. The form before (an add-on
// without that embed): it reads the penumbra at the pixel and at its 16 search taps (two rings of 8: the soft radius and
// half of it, clamped to the frame), here on the CPU.
static RaceResult SoftReach(const RaceResult& race, const Copy& soft, const Replayed& replayed) {
  RaceResult reach;
  const int width = static_cast<int>(soft.subresources.empty() ? 0 : soft.subresources[0].width);
  const int height = static_cast<int>(soft.subresources.empty() ? 0 : soft.subresources[0].height);
  if (width == 0 || race.count.size() != static_cast<size_t>(width) * static_cast<size_t>(height)) return reach;
  // Penumbra races only: two writers of one dispatch whose stored penumbra (half) differs, or more writers than the slots
  // (unknown). Raced() also counts occlusion and tint races, which the soft pass reads from the dump (injected).
  std::vector<bool> raced(race.count.size());
  for (size_t pixel = 0; pixel < raced.size(); ++pixel) {
    const uint32_t writers = race.count[pixel];
    bool apart = writers > RACE_SLOTS;
    for (uint32_t a = 0; a < writers && !apart; ++a) {
      for (uint32_t b = a + 1; b < writers && !apart; ++b) {
        const RaceTuple& first = race.Tuple(pixel, a);
        const RaceTuple& second = race.Tuple(pixel, b);
        apart = first.dispatch == second.dispatch && first.penumbra >= 0.f && second.penumbra >= 0.f
                && Quantize(first.penumbra, DXGI_FORMAT_R16_FLOAT) != Quantize(second.penumbra, DXGI_FORMAT_R16_FLOAT);
      }
    }
    raced[pixel] = apart;
  }
  reach.count.assign(race.count.size(), 0);
  if constexpr (sss::SOFT_READS_SUN) {
    auto& objects = sss::internal::runtime.objects;
    // The marks (bit 1: the penumbra there may be either writer's) at t5, the found bits at u1.
    std::vector<uint32_t> marks(raced.size());
    for (size_t pixel = 0; pixel < raced.size(); ++pixel) marks[pixel] = raced[pixel] ? 1u : 0u;
    const auto texture = [&](UINT bind, D3D11_USAGE usage, UINT cpu, const void* data, ComPtr<ID3D11Texture2D>* made) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = static_cast<UINT>(width), .Height = static_cast<UINT>(height), .MipLevels = 1, .ArraySize = 1,
                                         .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1}, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = cpu};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = static_cast<UINT>(width) * 4};
      if (const HRESULT result = device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, made->GetAddressOf()); FAILED(result)) {
        GpuStop("SoftReach: CreateTexture2D", result);
      }
    };
    ComPtr<ID3D11Texture2D> marked;
    ComPtr<ID3D11Texture2D> found;
    ComPtr<ID3D11Texture2D> staging;
    texture(D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0, marks.data(), &marked);
    texture(D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, 0, nullptr, &found);
    texture(0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, nullptr, &staging);
    ComPtr<ID3D11ShaderResourceView> marked_view;
    ComPtr<ID3D11UnorderedAccessView> found_view;
    if (const HRESULT result = device->CreateShaderResourceView(marked.Get(), nullptr, marked_view.GetAddressOf()); FAILED(result)) {
      GpuStop("SoftReach: CreateShaderResourceView", result);
    }
    if (const HRESULT result = device->CreateUnorderedAccessView(found.Get(), nullptr, found_view.GetAddressOf()); FAILED(result)) {
      GpuStop("SoftReach: CreateUnorderedAccessView", result);
    }
    // A texture made without data holds undefined values; the probe writes only the rendered part (pcss2 N3).
    constexpr std::array<UINT, 4> ZERO = {};
    context->ClearUnorderedAccessViewUint(found_view.Get(), ZERO.data());
    sss::internal::ComputeState::Bind(context.Get(), race_map.soft_reach.Get(),
                                      {objects.depth_srv.Get(), objects.occlusion_srv.Get(), objects.penumbra.srv.Get(), objects.parameters_srv.Get(),
                                       nullptr, marked_view.Get()},
                                      {nullptr, found_view.Get()},
                                      {replayed.soft_camera.Get(), replayed.soft_lighting.Get(), objects.settings.Get(), nullptr,
                                       objects.extended_settings.Get()});
    context->Dispatch((static_cast<UINT>(width) + 7) / 8, (static_cast<UINT>(height) + 7) / 8, 1);
    sss::internal::ComputeState::Bind(context.Get(), nullptr, {}, {}, {});
    context->CopyResource(staging.Get(), found.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (const HRESULT result = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped); FAILED(result)) {
      GpuStop("SoftReach: Map", result);
    }
    for (int y = 0; y < height; ++y) {
      const auto* row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch));
      for (int x = 0; x < width; ++x) {
        if (row[x] != 0) {
          reach.count[(static_cast<size_t>(y) * width) + x] = RACE_SLOTS + 1;
        }
      }
    }
    context->Unmap(staging.Get(), 0);
    return reach;
  }
  // HLSL round() rounds half to even (round_ne): std::nearbyint in the default rounding mode.
  std::array<std::array<int, 2>, 17> taps = {};  // [0] the pixel itself
  for (int search = 0; search < 16; ++search) {
    const float angle = (static_cast<float>(search) * (6.28318530f / 8.f)) + ((search >= 8) ? 0.39269908f : 0.f);
    const float distance = replayed.soft_reach_radius * ((search >= 8) ? 0.5f : 1.f);
    taps[search + 1] = {static_cast<int>(std::nearbyint(std::cos(angle) * distance)), static_cast<int>(std::nearbyint(std::sin(angle) * distance))};
  }
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      for (const auto& [dx, dy] : taps) {
        const size_t tap = (static_cast<size_t>(std::clamp(y + dy, 0, height - 1)) * width) + std::clamp(x + dx, 0, width - 1);
        if (!raced[tap]) continue;
        reach.count[(static_cast<size_t>(y) * width) + x] = RACE_SLOTS + 1;
        break;
      }
    }
  }
  return reach;
}

// One event's outputs against `want` (the dump's after, or another run's): per output its differing bytes; with
// `penumbra_reported` (against the race-map build) sss.penumbra's difference is printed, not counted.
static bool Check(const std::string& label, const Frame& frame, const json& event, const Replayed& replayed,
                  const std::function<const Copy*(const std::string&)>& want, const RaceResult* race, bool penumbra_reported = false) {
  bool equal = true;
  if (!replayed.mismatches.empty()) {
    for (const auto& mismatch : replayed.mismatches) std::printf("  %s: constant bytes differ: %s (void)\n", label.c_str(), mismatch.c_str());
    return false;
  }
  // The joint rule: in each Bend output a race pixel's value is one writer's (Compare clears the slots whose value it
  // does not hold); `no_writer` marks the pixels where the occlusion or the tint held none (the penumbra's are printed:
  // its writers come from the race-map build, see the header).
  std::vector<uint32_t> matching;
  std::vector<bool> no_writer;
  if (race != nullptr) {
    matching.resize(race->count.size());
    no_writer.resize(race->count.size());
  }
  for (const auto& [name, resource] : replayed.outputs) {
    const Copy* expected = want(name);
    if (expected == nullptr || resource == nullptr) continue;
    int channel = -1;
    if (name == "sss.occlusion") {
      channel = 0;
    } else if (name == "sss.penumbra") {
      channel = 1;
    } else if (name == "sss.tint") {
      channel = 2;
    }
    if (race != nullptr && channel >= 0) {
      for (size_t pixel = 0; pixel < matching.size(); ++pixel) {
        matching[pixel] = (1u << std::min(race->count[pixel], RACE_SLOTS)) - 1u;
      }
    }
    const auto got = Read(resource, *expected);
    const bool reached = name == "sss.soft" && replayed.soft_reach_radius > 0.f && race != nullptr;
    const RaceResult reach = reached ? SoftReach(*race, *expected, replayed) : RaceResult();
    if (reached) {
      const auto compared = Compare(got, *expected, &reach);
      const size_t masked = static_cast<size_t>(std::ranges::count(reach.count, RACE_SLOTS + 1));
      equal = equal && compared.bytes == 0;
      std::printf("  %s sss.soft (from its own penumbra): %s outside the %zu pixels whose taps read a penumbra race pixel (R-621)",
                  label.c_str(), (compared.bytes == 0) ? "equal" : "DIFFERS", masked);
      if (compared.bytes != 0) {
        std::printf(", %zu bytes apart (first at byte %zu)", compared.bytes, compared.first);
        PrintDifferences(got, *expected, &reach);
      }
      std::printf("\n");
      continue;
    }
    const auto compared = Compare(got, *expected, (channel >= 0) ? race : nullptr, channel, &matching);
    size_t output_no_writer = 0;
    if (race != nullptr && channel >= 0) {
      for (size_t pixel = 0; pixel < matching.size(); ++pixel) {
        if (!race->Raced(pixel) || matching[pixel] != 0) continue;
        ++output_no_writer;
        if (channel != 1) {
          no_writer[pixel] = true;
        }
      }
    }
    const bool reported = penumbra_reported && channel == 1;
    equal = equal && (compared.bytes == 0 || reported);
    std::printf("  %s %s%s: %s", label.c_str(), name.c_str(), (replayed.injected && name == "sss.soft") ? " (from the dump's occlusion)" : "",
                (compared.bytes == 0) ? "equal" : "DIFFERS");
    if (compared.bytes != 0) {
      std::printf(", %zu bytes apart (first at byte %zu)", compared.bytes, compared.first);
      PrintDifferences(got, *expected, (channel >= 0) ? race : nullptr);
    }
    if (reported && compared.bytes != 0) std::printf(" (printed, not counted)");
    if (race != nullptr && channel >= 0) std::printf(" (race pixels no writer gives: %zu%s)", output_no_writer, (channel == 1) ? ", not counted" : "");
    std::printf("\n");
  }
  if (race != nullptr) {
    size_t raced = 0;
    size_t bad = 0;
    size_t above_previous = 0;
    size_t overflow = 0;
    for (size_t pixel = 0; pixel < race->count.size(); ++pixel) {
      if (race->count[pixel] > PREVIOUS_RACE_SLOTS) {
        ++above_previous;
      }
      if (race->count[pixel] > RACE_SLOTS) {
        ++overflow;
      }
      if (!race->Raced(pixel)) continue;
      ++raced;
      if (no_writer[pixel]) {
        ++bad;
      }
    }
    equal = equal && bad == 0;
    std::printf("  %s race pixels: %zu, %zu with an occlusion or tint no writer gives; %zu above %u writers, %zu above %u (overflow)\n",
                label.c_str(), raced, bad, above_previous, PREVIOUS_RACE_SLOTS, overflow, RACE_SLOTS);
  }
  return equal;
}

// --skip's events: not replayed without failing the frame. --only's: these alone (the others "not asked").
static std::vector<std::string> skipped_events;
static std::vector<std::string> only_events;
// --chain 2: each ao.draw / bounce.sun_draw also run twice back to back (3.5, S10).
static int chain_length = 1;
// --log-shaders: each event's first replay prints its bound-shader lines (3.6, S6).
static bool log_shaders = false;
// The self test's flipped-byte control (5.3): this output's first-replay snapshot gets one byte flipped, so the second
// replay must differ and the event's verdict read FAIL.
static std::string flipped_output;
// The self test's kept-objects control (R-090): the frame's host objects dropped before the second replay, which must then
// make them again and read FAIL.
static bool drop_host_objects = false;

// A replay's outputs read back, shaped as the dump's afters (a failed readback stops the run: GpuStop).
static std::map<std::string, Copy> Snapshot(const Frame& frame, const json& event, const Replayed& replay) {
  std::map<std::string, Copy> outputs;
  for (const auto& [name, resource] : replay.outputs) {
    const Copy* like = Find(frame, event, "after", name);
    if (like == nullptr || resource == nullptr) continue;
    Copy copy = *like;
    const auto data = Read(resource, *like);
    for (size_t sub = 0; sub < copy.subresources.size(); ++sub) copy.subresources[sub].data = data[sub];
    outputs[name] = std::move(copy);
  }
  return outputs;
}

// The real build again: byte equal to `first` (the first replay's Snapshot) outside the race pixels (Bend's outputs)
// and everywhere else; its constant bytes checked as the first's, its own passes the first's (`first_passes`, M2).
// A draw-hosted event's second run makes no host object (R-090: BindHost kept the first run's).
// What differed (empty: nothing): an output's name, "passes", "constant bytes", "host objects", or "not replayed".
static std::vector<std::string> ReplayAgain(const std::string& label, const Frame& frame, const json& event, const RaceResult& race,
                                            const std::map<std::string, Copy>& first, const std::vector<std::string>& first_passes) {
  Kept kept;
  const size_t made_before = host_objects_made;
  const auto again = Replay(frame, event, &kept, false);
  if (!again.replayed) {
    std::printf("  %s second real-build replay: %s\n", label.c_str(), again.why.c_str());
    return {"not replayed"};
  }
  std::vector<std::string> differs;
  if (host_objects_made != made_before) {
    std::printf("  %s second real-build replay: %zu host objects made again\n", label.c_str(), host_objects_made - made_before);
    differs.emplace_back("host objects");
  }
  if (again.passes != first_passes) {
    std::printf("  %s second real-build replay: its passes differ (%zu, the first's %zu)\n", label.c_str(), again.passes.size(), first_passes.size());
    differs.emplace_back("passes");
  }
  for (const auto& mismatch : again.mismatches) {
    std::printf("  %s second real-build replay: constant bytes differ: %s (void)\n", label.c_str(), mismatch.c_str());
  }
  if (!again.mismatches.empty()) {
    differs.emplace_back("constant bytes");
  }
  for (const auto& [name, resource] : again.outputs) {
    const auto found = first.find(name);
    if (found == first.end()) continue;
    if (resource == nullptr) {
      std::printf("  %s second real-build replay %s: not made\n", label.c_str(), name.c_str());
      differs.push_back(name);
      continue;
    }
    // Read in the dump's packing: a first snapshot that is short differs.
    const auto got = Read(resource, *Find(frame, event, "after", name));
    const bool reached = name == "sss.soft" && again.soft_reach_radius > 0.f;
    const RaceResult reach = reached ? SoftReach(race, found->second, again) : RaceResult();
    const RaceResult* skipped = ((name == "sss.occlusion" || name == "sss.penumbra" || name == "sss.tint") ? &race : (reached ? &reach : nullptr));
    const auto compared = Compare(got, found->second, skipped);
    std::printf("  %s second real-build replay %s%s: %s", label.c_str(), name.c_str(),
                reached ? std::format(" (outside the {} pixels whose taps read a penumbra race pixel, R-621)",
                                      std::ranges::count(reach.count, RACE_SLOTS + 1)).c_str() : "",
                (compared.bytes == 0) ? "equal" : "DIFFERS");
    if (compared.bytes != 0) {
      std::printf(", %zu bytes apart (first at byte %zu)", compared.bytes, compared.first);
      PrintDifferences(got, found->second, skipped);
      differs.push_back(name);
    }
    std::printf("\n");
  }
  return differs;
}

// Every event of a frame replayed against its afters (H0); `out`: the replay's outputs written there (raw, per event).
// Each replayed event ends with its verdict line: PASS, or FAIL and the rules it broke (the dump's afters, the callback's
// checks, the race-map build, --against, the second replay), also put in `verdicts` by label (empty: PASS).
static bool Exact(const Frame& frame, const fs::path& out, const fs::path& against,
                  std::map<std::string, std::vector<std::string>>* verdicts = nullptr) {
  bool all = true;
  size_t replayed_count = 0;
  const auto join = [](const std::vector<std::string>& items) {
    std::string joined;
    for (const auto& item : items) joined += (joined.empty() ? "" : ", ") + item;
    return joined;
  };
  // Asked names the frame has no event of: printed, not failed (main refuses names that are no event's).
  for (const auto* asked : {&only_events, &skipped_events}) {
    for (const auto& name : *asked) {
      if (FindEvent(frame, name) == nullptr) {
        std::printf("  %s %s: not in this frame\n", (asked == &only_events) ? "--only" : "--skip", name.c_str());
      }
    }
  }
  for (const auto& event : frame.manifest["events"]) {
    Kept kept;
    const std::string name = event["name"];
    const std::string label = std::format("{}#{}", name, event["index"].get<int>());
    if (!only_events.empty() && std::ranges::find(only_events, name) == only_events.end()) {
      std::printf("  %s: not asked\n", label.c_str());
      continue;
    }
    const bool draw_hosted = std::ranges::find(DRAW_HOSTED, name) != DRAW_HOSTED.end();
    std::vector<std::string> broken;  // its verdict's rules
    // The race set first (the race-map build: its outputs kept), then the real build's outputs.
    RaceResult race;
    bool have_race = false;
    std::map<std::string, Copy> race_outputs;
    if (name == "sss.compute" && race_map.loaded) {
      Kept race_kept;
      auto racing = Replay(frame, event, &race_kept, true);
      if (racing.replayed) {
        race = std::move(racing.race);
        have_race = true;
        race_outputs = Snapshot(frame, event, racing);
      } else {
        std::printf("  %s: the race-map build: %s\n", label.c_str(), racing.why.c_str());
        broken.push_back("the race-map build: " + racing.why);
        all = false;
      }
    }
    shader_log_event = (log_shaders ? label : std::string());
    const auto replayed = Replay(frame, event, &kept, false);
    shader_log_event.clear();
    if (replayed.threw) {
      std::printf("  %s: %s (not judged; the frame's later events not judged: the device's state is unknown)\n", label.c_str(), replayed.why.c_str());
      all = false;
      break;
    }
    if (!replayed.replayed) {
      const bool listed = std::ranges::find(NOT_REPLAYED, name) != NOT_REPLAYED.end() || std::ranges::find(skipped_events, name) != skipped_events.end();
      std::printf("  %s: %s%s\n", label.c_str(), replayed.why.c_str(), listed ? "" : " (FAIL: replayable here; --skip names it)");
      all = all && listed;
      continue;
    }
    if (!replayed.unreached.empty()) {
      for (const auto& unreached : replayed.unreached) std::printf("  %s: %s (UNJUDGED)\n", label.c_str(), unreached.c_str());
      std::printf("  %s verdict: UNJUDGED: %s\n", label.c_str(), join(replayed.unreached).c_str());
      if (verdicts != nullptr) {
        (*verdicts)[label] = {"UNJUDGED: " + join(replayed.unreached)};
      }
      all = false;
      continue;
    }
    ++replayed_count;
    // Against the dump (H0); --settings' and --case's events changed what the dump has: shown, not counted.
    const bool dump_counts = CaseOf(name) == nullptr;
    if (!Check(dump_counts ? label : label + " (settings changed: not counted)", frame, event, replayed, [&](const std::string& output) {
          const auto host = replayed.against_host.find(output);
          return (host == replayed.against_host.end()) ? Find(frame, event, "after", output) : host->second;
        }, have_race ? &race : nullptr) && dump_counts) {
      broken.emplace_back("the dump's afters");
    }
    if (draw_hosted) {
      // Its callback ran its passes (d3d11_draw_replay.md 5.1 1g, 8.1 S0-b): its CPU state, each expected pass once,
      // every output the dump has an after of made, and every one the dump's frame changed changed here too (the bytes
      // against the dump: the lines above).
      std::vector<std::string> failed;
      for (const auto& [check, held] : replayed.checks) {
        if (!held) {
          failed.push_back(check);
        }
      }
      if (!replayed.mismatches.empty()) {
        failed.emplace_back("constant bytes differ");
      }
      if (replayed.passes != replayed.expected_passes) {
        failed.emplace_back("its passes");
      }
      size_t dump_changed = 0;
      for (const auto& [output, resource] : replayed.outputs) {
        const Copy* before = Find(frame, event, "before", output);
        const Copy* after = Find(frame, event, "after", output);
        if (after != nullptr && resource == nullptr) {
          failed.push_back(output + " not made");
          continue;
        }
        if (before == nullptr || after == nullptr || SameBytes(*before, *after)) continue;
        ++dump_changed;
        if (Compare(Read(resource, *before), *before).bytes == 0) {
          failed.push_back(output + " unchanged");
        }
      }
      if (dump_changed == 0) {
        failed.emplace_back("no output the dump's frame changed");
      }
      std::string passes;
      for (const auto& pass : replayed.passes) passes += " " + pass;
      std::string expected;
      for (const auto& pass : replayed.expected_passes) expected += " " + pass;
      std::printf("  branch %s: %s | passes%s (expected:%s)\n", label.c_str(), replayed.branch.c_str(), passes.c_str(), expected.c_str());
      if (name == "ao.draw") {
        std::printf("  %s ao.settings: fed (not a check: the replay feeds these bytes)\n", label.c_str());
      }
      std::printf("  %s callback: %s%s (%zu outputs the dump's frame changed)\n", label.c_str(), failed.empty() ? "PASS" : "FAIL: ", join(failed).c_str(),
                  dump_changed);
      if (!failed.empty()) {
        broken.push_back("the callback: " + join(failed));
      }
    }
    // The race-map build computes what the real build does: equal outside the race pixels, a writer's value at them.
    if (have_race && !Check(label + " against the race-map build", frame, event, replayed, [&](const std::string& output) {
          const auto found = race_outputs.find(output);
          return (found == race_outputs.end()) ? nullptr : &found->second;
        }, &race, true)) {
      broken.emplace_back("the race-map build");
    }
    // The real build again (after --out and --against, which read the first one's objects): byte equal to the first
    // outside the race pixels (Bend's outputs) and everywhere else.
    std::map<std::string, Copy> first_outputs;
    if (have_race || draw_hosted) {
      first_outputs = Snapshot(frame, event, replayed);
    }
    if (const auto flipped = first_outputs.find(flipped_output);
        flipped != first_outputs.end() && !flipped->second.subresources.empty() && !flipped->second.subresources[0].data.empty()) {
      flipped->second.subresources[0].data[0] ^= 1;
    }
    if (drop_host_objects) {
      frame.host_objects.clear();
    }
    if (!out.empty()) {
      const fs::path folder = out / label;
      fs::create_directories(folder);
      for (const auto& [output, resource] : replayed.outputs) {
        const Copy* like = Find(frame, event, "after", output);
        if (like == nullptr || resource == nullptr) continue;
        const auto data = Read(resource, *like);
        for (size_t sub = 0; sub < data.size(); ++sub) {
          std::ofstream(folder / std::format("{}.{}.bin", output, sub), std::ios::binary).write(reinterpret_cast<const char*>(data[sub].data()), data[sub].size());
        }
      }
      if (have_race) {
        std::ofstream(folder / "race_count.bin", std::ios::binary).write(reinterpret_cast<const char*>(race.count.data()), race.count.size() * 4);
        std::ofstream tuples_file(folder / "race_tuples.bin", std::ios::binary);
        for (const auto& half : race.tuples) tuples_file.write(reinterpret_cast<const char*>(half.data()), half.size() * sizeof(RaceTuple));
      }
    }
    if (!against.empty()) {
      // Lane against base: the other exe's outputs (its --out), its race map with this one's (the joint rule).
      const fs::path folder = against / label;
      RaceResult other_race;
      // Its files unusable (a missing one, another slot count's race map): the event failed, and its outputs are not
      // compared (their lines would be noise).
      bool other_failed = false;
      if (have_race && fs::exists(folder / "race_count.bin")) {
        const auto count = ReadFile(folder / "race_count.bin");
        const auto tuples = ReadFile(folder / "race_tuples.bin");
        const size_t pixels = count.size() / 4;
        const size_t half_bytes = pixels * RACE_HALF * sizeof(RaceTuple);
        // Each half's tuples are read by this build's slot count: another one's file would be read past its end.
        if (!fs::exists(folder / "race_tuples.bin")) {
          std::printf("  %s against %s: race_tuples.bin missing\n", label.c_str(), against.string().c_str());
          other_failed = true;
          broken.emplace_back("--against: race_tuples.bin missing");
        } else if (count.size() % 4 != 0 || tuples.size() != 2 * half_bytes) {
          other_failed = true;
          std::printf("  %s against %s: race_tuples.bin written with another slot count\n", label.c_str(), against.string().c_str());
          broken.emplace_back("--against: race_tuples.bin of another slot count");
        } else {
          other_race.count.resize(pixels);
          std::memcpy(other_race.count.data(), count.data(), count.size());
          for (size_t half = 0; half < 2; ++half) {
            other_race.tuples[half].resize(pixels * RACE_HALF);
            std::memcpy(other_race.tuples[half].data(), tuples.data() + (half * half_bytes), half_bytes);
          }
        }
      }
      if (!other_race.count.empty()) {
        // The race sets and each race pixel's writers (as a multiset) must be the same; an overflow on both sides passes.
        size_t apart = 0;
        for (size_t pixel = 0; pixel < std::min(race.count.size(), other_race.count.size()); ++pixel) {
          const bool raced = race.Raced(pixel);
          if (raced != other_race.Raced(pixel)) {
            ++apart;
            continue;
          }
          if (!raced || (race.count[pixel] > RACE_SLOTS && other_race.count[pixel] > RACE_SLOTS)) continue;
          auto key = [](const RaceTuple& t) { return std::make_tuple(t.dispatch, t.occlusion, t.penumbra, t.tint[0], t.tint[1], t.tint[2]); };
          std::vector<decltype(key(RaceTuple{}))> mine;
          std::vector<decltype(key(RaceTuple{}))> theirs;
          for (uint32_t slot = 0; slot < std::min(race.count[pixel], RACE_SLOTS); ++slot) mine.push_back(key(race.Tuple(pixel, slot)));
          for (uint32_t slot = 0; slot < std::min(other_race.count[pixel], RACE_SLOTS); ++slot) theirs.push_back(key(other_race.Tuple(pixel, slot)));
          std::ranges::sort(mine);
          std::ranges::sort(theirs);
          if (mine != theirs) {
            ++apart;
          }
        }
        std::printf("  %s against %s: %zu race pixels whose writers differ\n", label.c_str(), against.string().c_str(), apart);
        if (apart != 0) {
          broken.emplace_back("--against: race writers");
        }
      }
      // The other exe's files (MUST 2: a missing one fails, never reads as an empty output).
      std::vector<Copy> theirs;
      for (const auto& [output, resource] : replayed.outputs) {
        const Copy* like = Find(frame, event, "after", output);
        if (like == nullptr) continue;
        Copy copy = *like;
        for (auto& subresource : copy.subresources) {
          const fs::path file = folder / std::format("{}.{}.bin", output, subresource.index);
          if (!fs::exists(file)) {
            std::printf("  %s against %s: %s missing\n", label.c_str(), against.string().c_str(), file.filename().string().c_str());
            broken.push_back(std::format("--against: {} missing", file.filename().string()));
            other_failed = true;
          }
          subresource.data = ReadFile(file);
        }
        theirs.push_back(std::move(copy));
      }
      size_t index = 0;
      std::map<std::string, size_t> by_name;
      for (const auto& [output, resource] : replayed.outputs) {
        if (Find(frame, event, "after", output) != nullptr) {
          by_name[output] = index++;
        }
      }
      if (!other_failed && !Check(label + " against", frame, event, replayed, [&](const std::string& output) {
            const auto found = by_name.find(output);
            return (found == by_name.end()) ? nullptr : &theirs[found->second];
          }, have_race ? &other_race : nullptr)) {
        broken.emplace_back("--against");
      }
    }
    if (have_race || draw_hosted) {
      if (const auto differs = ReplayAgain(label, frame, event, race, first_outputs, replayed.passes); !differs.empty()) {
        broken.push_back("the second replay: " + join(differs));
      }
    }
    // --chain 2 (3.5, S10): run 1 as usual, then run 2 (the host's inputs alone set again, the frame one on), which reads
    // run 1's history; the pair twice, run 2 byte equal both times; run 2's outputs to --out's <label>~2, against
    // --against's <label>~2 (no dump of the next frame: lane against base only).
    if (chain_length == 2 && (name == "ao.draw" || name == "bounce.sun_draw")) {
      const std::string chain_label = label + "~2";
      std::array<std::map<std::string, Copy>, 2> second_runs;
      for (auto& second : second_runs) {
        Kept first_kept;
        const auto first = Replay(frame, event, &first_kept, false);
        chain_run = 1;
        Kept second_kept;
        const auto chained = Replay(frame, event, &second_kept, false);
        chain_run = 0;
        if (!first.replayed || !chained.replayed || !chained.unreached.empty()) {
          broken.push_back("chain run 2: " + (!chained.unreached.empty() ? chained.unreached[0] : (first.replayed ? chained.why : first.why)));
          break;
        }
        std::string chained_passes;
        for (const auto& pass : chained.passes) chained_passes += " " + pass;
        std::printf("  branch %s: %s | passes%s\n", chain_label.c_str(), chained.branch.c_str(), chained_passes.c_str());
        second = Snapshot(frame, event, chained);
      }
      std::vector<std::string> unequal;
      std::vector<std::string> apart;
      for (const auto& [output, copy] : second_runs[0]) {
        const auto read = [](const Copy& from) {
          std::vector<std::vector<uint8_t>> data;
          for (const auto& subresource : from.subresources) data.push_back(subresource.data);
          return data;
        };
        const auto again = second_runs[1].find(output);
        if (again == second_runs[1].end() || Compare(read(again->second), copy).bytes != 0) {
          unequal.push_back(output);
        }
        if (!out.empty()) {
          fs::create_directories(out / chain_label);
          for (const auto& subresource : copy.subresources) {
            std::ofstream(out / chain_label / std::format("{}.{}.bin", output, subresource.index), std::ios::binary)
                .write(reinterpret_cast<const char*>(subresource.data.data()), subresource.data.size());
          }
        }
        if (!against.empty()) {
          Copy theirs = copy;
          for (auto& subresource : theirs.subresources) {
            subresource.data = ReadFile(against / chain_label / std::format("{}.{}.bin", output, subresource.index));
          }
          if (const size_t bytes = Compare(read(copy), theirs).bytes; bytes != 0) {
            std::printf("  %s %s against %s: DIFFERS, %zu bytes apart\n", chain_label.c_str(), output.c_str(), against.string().c_str(), bytes);
            apart.push_back(output);
          }
        }
      }
      std::printf("  %s: %zu outputs, run 2 twice: %s%s\n", chain_label.c_str(), second_runs[0].size(), unequal.empty() ? "equal" : "DIFFERS: ",
                  join(unequal).c_str());
      if (second_runs[0].empty() || !unequal.empty()) {
        broken.push_back("chain run 2 twice: " + (second_runs[0].empty() ? std::string("no outputs") : join(unequal)));
      }
      if (!apart.empty()) {
        broken.push_back("chain run 2 --against: " + join(apart));
      }
    }
    std::printf("  %s verdict: %s%s\n", label.c_str(), broken.empty() ? "PASS" : "FAIL: ", join(broken).c_str());
    if (verdicts != nullptr) {
      (*verdicts)[label] = broken;
    }
    all = all && broken.empty();
  }
  std::printf("%s: %zu events replayed, %s\n", frame.folder.string().c_str(), replayed_count, all ? "all equal" : "NOT all equal");
  return all && replayed_count != 0;
}

// --time: each replayed event `n` times on the GPU (timestamps around its entry; its befores set again each time), one
// block of lab rows (ans.schema.json's block: rows by event, median / mad / trimmed mean / min / max in ms). A draw-hosted
// event's row runs from before its callback to after its post callback or scope (6.1), with a row for each of its own
// passes and one for its host command without them ("<event>/host": the game's draw; 6.2). --only: those events alone.
// Clocks (d3d11_draw_replay.md 6.1, S2; R-045's cause first): after each sample's GetData, outside its stamps, the GPU's
// graphics and memory clocks (NvAPI_GPU_GetAllClockFrequencies, CURRENT_FREQ), its P-state and NVAPI's perf-decrease
// reasons (thermal / power cap), a snapshot just after the sample, not a reading during it. The NVIDIA GPU is the one
// whose LUID is this device's adapter's (Rev 2's rule for more than one GPU, here always: WARP matches none, so its
// blocks say n/a and are never timing data). Every sample in order goes to <out>.raw.tsv (block "raw" names it); a
// hardware block with clocks other than "read" is invalid for P1 (6.3 c).
static bool Time(const Frame& frame, int n, const fs::path& out) {
  D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
  ComPtr<IDXGIDevice> dxgi;
  ComPtr<IDXGIAdapter> adapter;
  DXGI_ADAPTER_DESC adapter_desc = {};
  if (SUCCEEDED(device.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(adapter.GetAddressOf()))) adapter->GetDesc(&adapter_desc);
  std::string clocks = "n/a (built without nvapi.h)";
#if __has_include(<nvapi.h>)
  const char* nvapi = "built";
  NvPhysicalGpuHandle clock_gpu = nullptr;
  std::array<NvPhysicalGpuHandle, NVAPI_MAX_PHYSICAL_GPUS> gpus = {};
  NvU32 gpu_count = 0;
  if (NvAPI_Initialize() == NVAPI_OK && NvAPI_EnumPhysicalGPUs(gpus.data(), &gpu_count) == NVAPI_OK) {
    for (NvU32 index = 0; index < gpu_count; ++index) {
      LUID luid = {};
      if (NvAPI_GPU_GetAdapterIdFromPhysicalGpu(gpus[index], &luid) == NVAPI_OK && luid.LowPart == adapter_desc.AdapterLuid.LowPart
          && luid.HighPart == adapter_desc.AdapterLuid.HighPart) {
        clock_gpu = gpus[index];
      }
    }
    clocks = (clock_gpu != nullptr ? "read" : "n/a (no NVIDIA GPU with this adapter's LUID)");
  } else {
    clocks = "n/a (NvAPI_Initialize / EnumPhysicalGPUs failed)";
  }
#else
  const char* nvapi = "missing";
#endif
  // min / median / max of a sample list (copied: the raw order stays).
  const auto spread = [](std::vector<double> values) -> json {
    if (values.empty()) return nullptr;
    std::ranges::sort(values);
    return {{"min", values.front()}, {"median", values[values.size() / 2]}, {"max", values.back()}};
  };
  fs::path raw_path = out;
  raw_path += ".raw.tsv";
  std::ofstream raw(raw_path);
  raw << "row\tsample\tms\tsm_mhz\tmem_mhz\tpstate\tperf_decrease\n";
  std::vector<double> read_us;
  std::vector<double> sm_medians;
  json clock_rows = json::object();
  json rows = json::object();
  for (const auto& event : frame.manifest["events"]) {
    const std::string name = event["name"];
    const std::string label = std::format("{}#{}", name, event["index"].get<int>());
    if (!only_events.empty() && std::ranges::find(only_events, name) == only_events.end()) {
      std::printf("  %s: not asked\n", label.c_str());
      continue;
    }
    // Each row's samples in order: the event's (its label), a draw-hosted event's own passes' ("<label>/<pass>", the host
    // command's GAME and REST segments as "<label>/host"; 6.2).
    std::map<std::string, std::vector<double>> ms;
    std::vector<double> sm_mhz;
    std::vector<double> mem_mhz;
    uint32_t perf_decrease_any = 0;
    std::vector<std::string> first_passes;
    std::string void_why;
    for (int run = 0; run < n + 3 && void_why.empty(); ++run) {
      ComPtr<ID3D11Query> disjoint;
      ComPtr<ID3D11Query> begin;
      ComPtr<ID3D11Query> end;
      device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf());
      device->CreateQuery(&stamp_desc, begin.GetAddressOf());
      device->CreateQuery(&stamp_desc, end.GetAddressOf());
      Kept kept;
      // Replay fills the befores first (not timed), the stamps bracket the module's entry alone.
      context->Begin(disjoint.Get());
      stamps = {begin.Get(), end.Get()};
      const auto replayed = Replay(frame, event, &kept, false);
      stamps = {};
      context->End(disjoint.Get());
      // A run that fails a check gives no row (6.2): constant bytes not the dump's (the module returned before its passes,
      // pass_dump::Bytes), a draw-hosted event's own passes not run 1's (M2), a mark past its stamps.
      if (!replayed.replayed) {
        void_why = replayed.why;
      } else if (!replayed.mismatches.empty()) {
        void_why = "constant bytes differ: " + replayed.mismatches[0];
      } else if (!replayed.unreached.empty()) {
        void_why = replayed.unreached[0];
      } else if (replayed.unstamped) {
        void_why = "its own passes ran out of stamps";
      } else if (run == 0) {
        first_passes = replayed.passes;
      } else if (replayed.passes != first_passes) {
        void_why = std::format("run {}'s own passes are not run 1's (M2)", run + 1);
      }
      if (!void_why.empty()) break;
      D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data = {};
      while (context->GetData(disjoint.Get(), &data, sizeof(data), 0) == S_FALSE) std::this_thread::yield();
      const bool draw_hosted = !replayed.segments.empty();
      std::vector<UINT64> ticks((draw_hosted ? replayed.segments.size() : 1) + 1);
      for (size_t index = 0; index < ticks.size(); ++index) {
        ID3D11Query* stamp = (draw_hosted ? own_stamps[index].Get() : ((index == 0) ? begin.Get() : end.Get()));
        while (context->GetData(stamp, &ticks[index], sizeof(UINT64), 0) == S_FALSE) std::this_thread::yield();
      }
      if (run < 3 || data.Disjoint) continue;
      const auto to_ms = [&](UINT64 from, UINT64 to) { return static_cast<double>(to - from) * 1000.0 / static_cast<double>(data.Frequency); };
      // S11: the segments are consecutive stamps, so they sum to the span exactly; a stamp out of order (a segment below
      // zero) or one missed shows as more than one tick apart.
      UINT64 segments_ticks = 0;
      for (size_t index = 0; index + 1 < ticks.size(); ++index) segments_ticks += std::max(ticks[index + 1], ticks[index]) - ticks[index];
      if (ticks.back() < ticks.front() || segments_ticks - (ticks.back() - ticks.front()) > 1) {
        void_why = std::format("S11: its segments sum to {} ticks, its span {}", segments_ticks, static_cast<int64_t>(ticks.back() - ticks.front()));
        break;
      }
      const size_t sample = ms[label].size();
      ms[label].push_back(to_ms(ticks.front(), ticks.back()));
      std::map<std::string, double> segment_ms;
      for (size_t index = 0; index < replayed.segments.size(); ++index) {
        segment_ms[std::format("{}/{}", label, replayed.segments[index])] += to_ms(ticks[index], ticks[index + 1]);
      }
      for (const auto& [row, value] : segment_ms) ms[row].push_back(value);
      std::string pstate_text = "na";
      std::string decrease_text = "na";
#if __has_include(<nvapi.h>)
      if (clock_gpu != nullptr) {
        const auto read_start = std::chrono::steady_clock::now();
        NV_GPU_CLOCK_FREQUENCIES frequencies = {.version = NV_GPU_CLOCK_FREQUENCIES_VER, .ClockType = NV_GPU_CLOCK_FREQUENCIES_CURRENT_FREQ};
        NV_GPU_PERF_PSTATE_ID pstate = NVAPI_GPU_PERF_PSTATE_UNDEFINED;
        NvU32 decrease = 0;
        const bool clock_read = NvAPI_GPU_GetAllClockFrequencies(clock_gpu, &frequencies) == NVAPI_OK;
        const bool pstate_read = NvAPI_GPU_GetCurrentPstate(clock_gpu, &pstate) == NVAPI_OK;
        const bool decrease_read = NvAPI_GPU_GetPerfDecreaseInfo(clock_gpu, &decrease) == NVAPI_OK;
        read_us.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - read_start).count());
        // A failed clock read fails the block closed (6.1); P-state and perf decrease are REPORT (n/a stays printed).
        if (!clock_read || !frequencies.domain[NVAPI_GPU_PUBLIC_CLOCK_GRAPHICS].bIsPresent) clocks = "n/a (a clock read failed)";
        sm_mhz.push_back(frequencies.domain[NVAPI_GPU_PUBLIC_CLOCK_GRAPHICS].frequency / 1000.0);
        mem_mhz.push_back(frequencies.domain[NVAPI_GPU_PUBLIC_CLOCK_MEMORY].frequency / 1000.0);
        if (pstate_read) pstate_text = std::format("P{}", static_cast<int>(pstate));
        if (decrease_read) {
          decrease_text = std::format("{:#x}", decrease);
          perf_decrease_any |= decrease;
        }
      }
#endif
      const std::string clock_text = std::format("{}\t{}\t{}\t{}", sm_mhz.empty() ? std::string("na") : std::format("{:.1f}", sm_mhz.back()),
                                                 mem_mhz.empty() ? std::string("na") : std::format("{:.1f}", mem_mhz.back()), pstate_text, decrease_text);
      for (const auto& [row, values] : ms) {
        if (values.size() == sample + 1) {
          raw << std::format("{}\t{}\t{:.6f}\t{}\n", row, sample, values.back(), clock_text);
        }
      }
    }
    if (!void_why.empty()) {
      std::printf("  %s: void, no row: %s\n", label.c_str(), void_why.c_str());
      continue;
    }
    if (ms.empty()) continue;
    if (!sm_mhz.empty()) sm_medians.push_back(spread(sm_mhz)["median"].get<double>());
    clock_rows[label] = {{"sm_clock_mhz", spread(sm_mhz)}, {"mem_clock_mhz", spread(mem_mhz)}, {"perf_decrease_any", std::format("{:#x}", perf_decrease_any)}};
    for (auto& [row, values] : ms) {
      // A pass in some runs only would be a pass list that changed (refused above).
      std::ranges::sort(values);
      const double median = values[values.size() / 2];
      std::vector<double> deviations;
      for (double value : values) deviations.push_back(std::fabs(value - median));
      std::ranges::sort(deviations);
      const double mad = deviations[deviations.size() / 2];
      const size_t trim = values.size() / 10;
      double sum = 0.0;
      for (size_t index = trim; index < values.size() - trim; ++index) sum += values[index];
      size_t outliers = 0;
      for (double value : values) outliers += (std::fabs(value - median) > 5.0 * std::max(mad, 1e-6)) ? 1 : 0;
      rows[row] = {{"median", median}, {"mad", mad}, {"trimmed_mean", sum / static_cast<double>(values.size() - (2 * trim))}, {"min", values.front()},
                   {"max", values.back()}, {"n", values.size()}, {"outliers", outliers}};
      std::printf("  %s: %.4f ms (median of %zu)\n", row.c_str(), median, values.size());
    }
  }
  // The block's other fields: what the replay knows (the lab's runner adds arm, t and other_gpu).
  DXGI_QUERY_VIDEO_MEMORY_INFO memory = {};
  ComPtr<IDXGIAdapter3> adapter3;
  if (adapter && SUCCEEDED(adapter.As(&adapter3))) adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memory);
  // gpu_clock_mhz (ans.schema.json: >= 1): the median of the rows' median SM clocks once read, else today's placeholder 1.
  const double gpu_clock_mhz = (clocks == "read" && !sm_medians.empty() ? spread(sm_medians)["median"].get<double>() : 1.0);
  std::printf("  clocks: %s (nvapi %s), median SM %.0f MHz\n", clocks.c_str(), nvapi, gpu_clock_mhz);
  const json block = {{"rows", rows}, {"gpu_clock_mhz", gpu_clock_mhz}, {"vram_usage_mb", memory.CurrentUsage >> 20}, {"vram_budget_mb", memory.Budget >> 20},
                      {"reset", "none"}, {"timing", "passes"}, {"frames", n}, {"warm", 3}, {"raw", raw_path.string()}, {"source", frame.folder.string()},
                      {"compute_restores", resident_compute ? "resident" : "upload"}, {"draw_restores", "resident"}, {"settle", settle},
                      {"nvapi", nvapi}, {"clocks", clocks}, {"clock_note", "a snapshot after each sample's GetData, outside its stamps"},
                      {"clock_read_us", spread(read_us)}, {"clock_rows", clock_rows}};
  std::ofstream(out) << block.dump(1) << "\n";
  return !rows.empty();
}

// ---- The driver profile (S14, read only) ------------------------------------------------------------------------------

static void Profile(const std::vector<std::wstring>& exes) {
#if __has_include(<nvapi.h>)
  if (NvAPI_Initialize() != NVAPI_OK) {
    std::printf("profile: no NVAPI\n");
    return;
  }
  NvDRSSessionHandle session = nullptr;
  if (NvAPI_DRS_CreateSession(&session) != NVAPI_OK || NvAPI_DRS_LoadSettings(session) != NVAPI_OK) {
    std::printf("profile: the driver's settings could not be read\n");
    return;
  }
  const std::array<std::pair<NvU32, const char*>, 8> KEYS = {{{ANISO_MODE_SELECTOR_ID, "anisotropy mode"},
                                                             {ANISO_MODE_LEVEL_ID, "anisotropy level"},
                                                             {QUALITY_ENHANCEMENTS_ID, "texture filtering quality"},
                                                             {LODBIASADJUST_ID, "LOD bias"},
                                                             {AUTO_LODBIASADJUST_ID, "driver-controlled LOD bias"},
                                                             {PS_TEXFILTER_NO_NEG_LODBIAS_ID, "negative LOD bias clamp"},
                                                             {PS_TEXFILTER_ANISO_OPTS2_ID, "anisotropic sample optimization"},
                                                             {PS_TEXFILTER_BILINEAR_IN_ANISO_ID, "trilinear optimization"}}};
  for (const auto& exe : exes) {
    NVDRS_APPLICATION application = {.version = NVDRS_APPLICATION_VER};
    NvDRSProfileHandle profile = nullptr;
    NvAPI_UnicodeString name = {};
    for (size_t index = 0; index < exe.size() && index + 1 < NVAPI_UNICODE_STRING_MAX; ++index) name[index] = static_cast<NvU16>(exe[index]);
    const bool own = NvAPI_DRS_FindApplicationByName(session, name, &profile, &application) == NVAPI_OK;
    if (!own) NvAPI_DRS_GetBaseProfile(session, &profile);
    std::printf("profile of %ls (%s):\n", exe.c_str(), own ? "its own" : "none: the base profile");
    for (const auto& [key, label] : KEYS) {
      NVDRS_SETTING setting = {.version = NVDRS_SETTING_VER};
      if (NvAPI_DRS_GetSetting(session, profile, key, &setting) == NVAPI_OK) {
        std::printf("  %s: %#x (%s)\n", label, setting.u32CurrentValue, setting.settingLocation == NVDRS_CURRENT_PROFILE_LOCATION ? "set there" : "inherited");
      } else {
        std::printf("  %s: the driver's default\n", label);
      }
    }
  }
  NvAPI_DRS_DestroySession(session);
#else
  std::printf("profile: built without nvapi.h\n");
#endif
}

// ---- The self test ----------------------------------------------------------------------------------------------------

// The self test's shaders (D3DCompile): its game draws' interpolants, and its synthetic AO pixel shader, whose CRC is the
// pre-check's one exemption (N5) in the self test and in its runs of this exe (--synthetic-ao).
constexpr const char* SYNTHETIC_INTERPOLANTS = "float4 position : SV_Position; float2 uv : TEXCOORD0; float2 uv1 : TEXCOORD1;";
static const std::string SYNTHETIC_AO_SHADER = std::format(
    "Texture2D<float4> depth : register(t0); SamplerState depth_sampler : register(s0);"
    " struct In {{ {} }}; float4 main(In i) : SV_Target {{ return depth.SampleLevel(depth_sampler, i.uv, 0.f).rrrr; }}",
    SYNTHETIC_INTERPOLANTS);

// A synthetic frame for each module: a ground plane and boxes seen from above at an angle (the depth), a camera in
// Attila's layout, the sun's direction, a reflection target and an AO texture of noise.
struct Synthetic {
  UINT width = 3840;  // 4K (ATN: every test at 3840 x 2160 on the GPU)
  UINT height = 2160;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_srv;
  // The same depth in a depth-stencil texture (R24G8, as the game's): SSR reads it, so its dump input is one D3D11 takes
  // no initial data for (Make drops the binding).
  ComPtr<ID3D11Texture2D> depth_stencil;
  ComPtr<ID3D11ShaderResourceView> depth_stencil_srv;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> lighting;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11ShaderResourceView> target_srv;
  ComPtr<ID3D11Texture2D> ao;
  ComPtr<ID3D11ShaderResourceView> ao_srv;
  // The game's AO and sun draws (5.4): a full-screen 4-vertex strip (its vertex buffer and layout), their tiny shaders
  // (registered in pass_dump as its OnInitPipeline would), the AO's point sampler and R16F target, the sun's light
  // (R11G11B10) under a read-only depth-stencil view with stencil 1 on the left half (the draw's stencil test EQUAL 1).
  ComPtr<ID3D11Buffer> strip;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11VertexShader> game_vs;
  ComPtr<ID3D11PixelShader> ao_ps;
  ComPtr<ID3D11PixelShader> sun_ps;
  ComPtr<ID3D11Buffer> ao_constants;
  ComPtr<ID3D11SamplerState> point;
  ComPtr<ID3D11RenderTargetView> ao_target;
  ComPtr<ID3D11RenderTargetView> light;
  ComPtr<ID3D11DepthStencilView> read_only_depth;
  ComPtr<ID3D11DepthStencilState> stencil_equal;
  // Two lights a light draw (sss.lights): float4 position and reach, float3 colour (stride 32).
  ComPtr<ID3D11Buffer> instances;
};

static Synthetic MakeSynthetic(uint32_t seed) {
  Synthetic s;
  std::mt19937 random(seed);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  // Depth: standard (near 0); a plane rising toward the top with boxes standing on it (laid out in 320 x 180 units).
  const float unit_x = static_cast<float>(s.width) / 320.f;
  const float unit_y = static_cast<float>(s.height) / 180.f;
  std::vector<float> depth(size_t{s.width} * s.height);
  for (UINT y = 0; y < s.height; ++y) {
    for (UINT x = 0; x < s.width; ++x) {
      float d = 0.9f + 0.09f * (1.f - static_cast<float>(y) / static_cast<float>(s.height));
      for (int box = 0; box < 6; ++box) {
        const float bx = (40.f + 45.f * static_cast<float>(box)) * unit_x;
        const float by = (60.f + 15.f * static_cast<float>(box % 3)) * unit_y;
        if (std::fabs(static_cast<float>(x) - bx) < 12.f * unit_x && static_cast<float>(y) > by
            && static_cast<float>(y) < by + (50.f * unit_y)) {
          // Raised by 60 rows of the plane, as at 320 x 180: Bend's march (pixels) climbs 1 / unit_y as far a pixel, so a
          // fixed 0.03 left every 4K pixel unshadowed (12-04 GPU run: occlusion 0 everywhere, the fewer-samples control equal).
          d -= 0.03f / unit_y;
        }
      }
      depth[(y * s.width) + x] = d;
    }
  }
  const D3D11_TEXTURE2D_DESC depth_desc = {s.width, s.height, 1, 1, DXGI_FORMAT_R32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA depth_data = {depth.data(), s.width * 4, 0};
  device->CreateTexture2D(&depth_desc, &depth_data, s.depth.GetAddressOf());
  device->CreateShaderResourceView(s.depth.Get(), nullptr, s.depth_srv.GetAddressOf());
  // The depth-stencil copy: 24-bit depth packed into an R24G8 texture made with it, copied into the depth-stencil one.
  std::vector<uint32_t> packed(depth.size());
  // Stencil 1 (bits 24-31) on the left half: the sun draw's stencil test passes there only.
  for (size_t texel = 0; texel < depth.size(); ++texel) {
    packed[texel] = static_cast<uint32_t>(std::lround(depth[texel] * 16777215.f)) | ((texel % s.width < s.width / 2) ? (1u << 24) : 0u);
  }
  ComPtr<ID3D11Texture2D> packed_depth;
  const D3D11_TEXTURE2D_DESC packed_desc = {s.width, s.height, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA packed_data = {packed.data(), s.width * 4, 0};
  device->CreateTexture2D(&packed_desc, &packed_data, packed_depth.GetAddressOf());
  const D3D11_TEXTURE2D_DESC stencil_desc = {s.width, s.height, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT,
                                             D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL, 0, 0};
  device->CreateTexture2D(&stencil_desc, nullptr, s.depth_stencil.GetAddressOf());
  context->CopyResource(s.depth_stencil.Get(), packed_depth.Get());
  const D3D11_SHADER_RESOURCE_VIEW_DESC stencil_view = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                        .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  device->CreateShaderResourceView(s.depth_stencil.Get(), &stencil_view, s.depth_stencil_srv.GetAddressOf());
  // Camera: projection (60 degrees high) at c5, its inverse at c17, view projection = projection (view identity) at c9 / c21,
  // inv_view identity at c13, the position 0, near / far at c25.
  std::array<float, 30 * 4> constants = {};
  const float tan_half = std::tan(30.f * 3.14159265f / 180.f);
  const float aspect = static_cast<float>(s.width) / static_cast<float>(s.height);
  const float n = 0.5f;
  const float f = 3000.f;
  const std::array<std::array<float, 4>, 4> projection = {{{1.f / (tan_half * aspect), 0, 0, 0}, {0, 1.f / tan_half, 0, 0}, {0, 0, f / (f - n), 1}, {0, 0, -n * f / (f - n), 0}}};
  const std::array<std::array<float, 4>, 4> inverse = {{{tan_half * aspect, 0, 0, 0}, {0, tan_half, 0, 0}, {0, 0, 0, (n - f) / (n * f)}, {0, 0, 1, 1.f / n}}};
  const std::array<std::array<float, 4>, 4> identity = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
  const auto put = [&](UINT base, const auto& m) {
    for (int i = 0; i < 4; ++i) {
      for (int j = 0; j < 4; ++j) constants[((base + j) * 4) + i] = m[i][j];
    }
  };
  put(1, identity);
  put(5, projection);
  put(9, projection);
  put(13, identity);
  put(17, inverse);
  put(21, inverse);
  constants[25 * 4] = n;
  constants[(25 * 4) + 1] = f;
  // The screen and viewport sizes and their inverses (c27, c29: the AO shaders' uv and view scale).
  for (const UINT row : {27u, 29u}) {
    constants[row * 4] = static_cast<float>(s.width);
    constants[(row * 4) + 1] = static_cast<float>(s.height);
    constants[(row * 4) + 2] = 1.f / static_cast<float>(s.width);
    constants[(row * 4) + 3] = 1.f / static_cast<float>(s.height);
  }
  const auto buffer = [&](const void* data, UINT bytes, ComPtr<ID3D11Buffer>* made) {
    const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    const D3D11_SUBRESOURCE_DATA initial = {data, 0, 0};
    device->CreateBuffer(&desc, &initial, made->GetAddressOf());
  };
  buffer(constants.data(), sizeof(constants), &s.camera);
  // The game's AO constants (ssao_resolve_PS, b1): steps, directions, radius, its resolution (3/4) and field of view.
  const std::array<float, 12> ao_constants = {4.f, 4.f, 1.f, 0.f, 1.f, 1.f, static_cast<float>(s.width) * 0.75f, static_cast<float>(s.height) * 0.75f,
                                              60.f * 3.14159265f / 180.f, 1.f, 0.f, 4.f};
  buffer(ao_constants.data(), sizeof(ao_constants), &s.ao_constants);
  // The sun's travel direction at float 1 (Attila's lighting_VS_PS): from the upper left, down into the screen.
  std::array<float, 16> lighting = {};
  const float sun[3] = {0.5f, -0.6f, 0.62f};
  std::copy(std::begin(sun), std::end(sun), lighting.begin() + 1);
  buffer(lighting.data(), sizeof(lighting), &s.lighting);
  // The reflection target (RGBA16F noise) and the AO (R8 noise).
  std::vector<uint16_t> colour(size_t{s.width} * s.height * 4);
  for (auto& value : colour) value = DirectX::PackedVector::XMConvertFloatToHalf(unit(random));
  const D3D11_TEXTURE2D_DESC target_desc = {s.width, s.height, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                            D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
  const D3D11_SUBRESOURCE_DATA target_data = {colour.data(), s.width * 8, 0};
  device->CreateTexture2D(&target_desc, &target_data, s.target.GetAddressOf());
  device->CreateShaderResourceView(s.target.Get(), nullptr, s.target_srv.GetAddressOf());
  std::vector<uint8_t> ao(size_t{s.width} * s.height);
  for (auto& value : ao) value = static_cast<uint8_t>(unit(random) * 255.f);
  const D3D11_TEXTURE2D_DESC ao_desc = {s.width, s.height, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA ao_data = {ao.data(), s.width, 0};
  device->CreateTexture2D(&ao_desc, &ao_data, s.ao.GetAddressOf());
  device->CreateShaderResourceView(s.ao.Get(), nullptr, s.ao_srv.GetAddressOf());

  // The game's draws: their shaders (D3DCompile), registered as pass_dump's OnInitPipeline would (by native object).
  const auto vs = Compile(std::format("struct Out {{ {} }}; Out main(float2 position : POSITION) {{ Out o; o.position = float4(position, 0.f, 1.f);"
                                      " o.uv = position * float2(0.5f, -0.5f) + 0.5f; o.uv1 = o.uv; return o; }}",
                                      SYNTHETIC_INTERPOLANTS),
                          "vs_5_0");
  const auto ao_ps = Compile(SYNTHETIC_AO_SHADER, "ps_5_0");
  const auto sun_ps = Compile(std::format("struct In {{ {} }}; float4 main(In i) : SV_Target {{ return float4(i.uv, 0.25f, 1.f); }}", SYNTHETIC_INTERPOLANTS),
                              "ps_5_0");
  device->CreateVertexShader(vs.data(), vs.size(), nullptr, s.game_vs.GetAddressOf());
  device->CreatePixelShader(ao_ps.data(), ao_ps.size(), nullptr, s.ao_ps.GetAddressOf());
  device->CreatePixelShader(sun_ps.data(), sun_ps.size(), nullptr, s.sun_ps.GetAddressOf());
  const D3D11_INPUT_ELEMENT_DESC element = {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32_FLOAT, .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA};
  device->CreateInputLayout(&element, 1, vs.data(), vs.size(), s.layout.GetAddressOf());
  {
    auto& dump_state = dump::internal::state;
    const std::unique_lock lock(dump_state.mutex);
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.game_vs.Get())] = vs;
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.ao_ps.Get())] = ao_ps;
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.sun_ps.Get())] = sun_ps;
    dump_state.layouts[reinterpret_cast<uintptr_t>(s.layout.Get())] =
        std::format(R"([{{"semantic":"POSITION","index":0,"format":{},"slot":0,"offset":0,"stride":8,"step_rate":0}}])", static_cast<int>(DXGI_FORMAT_R32G32_FLOAT));
  }
  // The pre-check's one exemption (N5): the synthetic AO shader's CRC.
  ao_draw.shader_hash = renodx::utils::hash::ComputeCRC32(ao_ps.data(), ao_ps.size());
  constexpr std::array<float, 8> STRIP = {-1.f, -1.f, -1.f, 1.f, 1.f, -1.f, 1.f, 1.f};
  const D3D11_BUFFER_DESC strip_desc = {.ByteWidth = sizeof(STRIP), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA strip_data = {STRIP.data(), 0, 0};
  device->CreateBuffer(&strip_desc, &strip_data, s.strip.GetAddressOf());
  const D3D11_SAMPLER_DESC point_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                         .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&point_desc, s.point.GetAddressOf());
  const auto target = [&](DXGI_FORMAT format, ComPtr<ID3D11RenderTargetView>* view) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = s.width, .Height = s.height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> texture;
    device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
    device->CreateRenderTargetView(texture.Get(), nullptr, view->GetAddressOf());
  };
  target(DXGI_FORMAT_R16_FLOAT, &s.ao_target);
  target(DXGI_FORMAT_R11G11B10_FLOAT, &s.light);
  const D3D11_DEPTH_STENCIL_VIEW_DESC read_only = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
                                                   .Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL};
  device->CreateDepthStencilView(s.depth_stencil.Get(), &read_only, s.read_only_depth.GetAddressOf());
  D3D11_DEPTH_STENCIL_DESC stencil_desc_state = {.DepthEnable = FALSE, .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0};
  stencil_desc_state.FrontFace = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = D3D11_STENCIL_OP_KEEP,
                                  .StencilFunc = D3D11_COMPARISON_EQUAL};
  stencil_desc_state.BackFace = stencil_desc_state.FrontFace;
  device->CreateDepthStencilState(&stencil_desc_state, s.stencil_equal.GetAddressOf());
  const D3D11_BUFFER_DESC instances_desc = {.ByteWidth = 4 * 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  device->CreateBuffer(&instances_desc, nullptr, s.instances.GetAddressOf());
  return s;
}

// The module calls one frame makes (sss: plain with Softness in frame 1, extended with Softer and Auto Thickness from
// frame 2: its penumbra, made in frame 2, is an event input from frame 3 on; two light draws a frame, marched from frame
// 2 on: last frame's, with Torch and Fire Shadows "All" and a range, b9's last row), then the game's AO draw (bitmask at
// 3/4, Temporal Smoothing and the Denoiser) and its sun draw (Light Bounce at half, the Denoiser; Directional in frame 3)
// through the callbacks as command_action runs them (RunDraw).
static void RunSynthetic(const Synthetic& s, int frame) {
  auto& sss_runtime = sss::internal::runtime;
  ++sss_runtime.frame;
  sss_runtime.settings = {.enabled = true, .samples = 120.f, .softness = ((frame == 1) ? 1.5f : 0.f), .lights_every = lights::EVERY_LIGHT,
                          .lights = 4, .light_range = 1000.f};
  if (frame >= 2) {
    sss_runtime.settings.auto_thickness = true;
    sss_runtime.settings.sun_disk = 2.f;
  }
  if (sss::internal::Prepare(device.Get(), s.width, s.height)) {
    sss::internal::Compute(context.Get(), s.depth_srv.Get(), false, s.camera.Get(), s.lighting.Get(), 1, nullptr, nullptr);
    sss_runtime.computed_frame = sss_runtime.frame;
  }
  // Lights ahead of the camera (view space: z forward), on the boxes' side of the plane, moving right each frame (each
  // frame's march, of last frame's lights, changes its outputs).
  std::array<float, 32> light_instances = {-20.f, -10.f, 80.f, 30.f, 1.f, 0.6f, 0.2f, 0.f, 15.f, -12.f, 120.f, 40.f, 0.8f, 0.8f, 1.f, 0.f,
                                           0.f,   -8.f,  60.f, 25.f, 1.f, 0.3f, 0.1f, 0.f, 30.f, -15.f, 150.f, 50.f, 0.5f, 1.f, 0.5f, 0.f};
  for (size_t light = 0; light < 4; ++light) light_instances[light * 8] += 5.f * static_cast<float>(frame);
  context->UpdateSubresource(s.instances.Get(), 0, nullptr, light_instances.data(), 0, 0);
  for (const UINT first : {0u, 64u}) lights::OnLightDraw(context.Get(), {.buffer = s.instances.Get(), .first = first, .count = 2, .stride = 32, .colour = 16});
  auto& ssr_runtime = ssr::internal::runtime;
  ++ssr_runtime.frame;
  ssr_runtime.enabled = true;
  ssr_runtime.denoise = true;
  D3D11_TEXTURE2D_DESC target_desc = {};
  s.target->GetDesc(&target_desc);
  if (ssr::internal::Prepare(device.Get(), s.width, s.height) && ssr::internal::PrepareResolve(device.Get(), target_desc)) {
    ssr::internal::Build(context.Get(), s.depth_stencil_srv.Get());
    constexpr FLOAT HIT[4] = {0.25f, 0.75f, 0.f, 0.f};
    context->ClearRenderTargetView(ssr_runtime.objects.hit_rtv.Get(), HIT);
    ssr::internal::Resolve(context.Get(), s.target.Get(), s.depth_stencil_srv.Get(), s.camera.Get());
  }
  auto& ao_runtime = aof::internal::runtime;
  ++ao_runtime.frame;
  ao_runtime.settings = {.temporal = true, .edge_fix = true, .denoise = true};
  if (aof::internal::Prepare(device.Get(), s.width, s.height)) {
    aof::internal::Filter(context.Get(), s.ao_srv.Get(), s.depth_srv.Get(), false, s.camera.Get(), nullptr);
    ao_runtime.filtered_frame = ao_runtime.frame;
  }

  // The game's two draws: a full-screen strip each, its draw's arguments kept as pass_dump's OnDraw would.
  const auto game_draw = [&](ID3D11PixelShader* shader) {
    context->ClearState();
    constexpr UINT STRIDE = 8;
    constexpr UINT OFFSET = 0;
    context->IASetInputLayout(s.layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context->IASetVertexBuffers(0, 1, s.strip.GetAddressOf(), &STRIDE, &OFFSET);
    context->VSSetShader(s.game_vs.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetConstantBuffers(0, 1, s.camera.GetAddressOf());
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(s.width), .Height = static_cast<float>(s.height), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    const std::unique_lock lock(dump::internal::state.mutex);
    dump::internal::state.draw = R"({"kind":"draw","vertex_count":4,"instance_count":1,"first_vertex":0,"first_instance":0})";
  };
  const json draw = {{"kind", "draw"}, {"vertex_count", 4}, {"instance_count", 1}, {"first_vertex", 0}, {"first_instance", 0}};
  bool posted = false;
  static ShaderInjectData injection = {};
  injection.ssao_mode = 1.f;
  injection.ssao_strength = 1.f;
  injection.ssao_radius = 1.f;
  injection.units_per_metre = 1.f;
  injection.ssao_thickness = 0.5f;
  injection.ssao_directions = 1.f;
  injection.ssao_denoise = 1.f;
  injection.ssao_scale = 4.f / 3.f;
  injection.ssao_resolution = 1.f;
  injection.ssao_temporal = 1.f;
  // The tile's turn under Temporal Smoothing (ao_pass.hpp Update's code: 1 + frame % 24).
  injection.ssao_frame = static_cast<float>(1 + frame % 24);
  auto& ao_draw_runtime = ao::internal::runtime;
  ao_draw_runtime.bitmask = true;
  ao_draw_runtime.temporal = ao_draw_runtime.temporal_row = true;
  ao_draw_runtime.denoise = ao_draw_runtime.denoise_row = true;
  ao_draw_runtime.noise = injection.ssao_frame;
  ao_draw_runtime.scale = 4.f / 3.f;
  ao_draw_runtime.own_targets = true;
  ao_draw_runtime.settings = &injection;
  ao_draw_runtime.settings_size = sizeof(injection);
  ++ao_draw_runtime.frame;
  game_draw(s.ao_ps.Get());
  context->PSSetShaderResources(0, 1, s.depth_srv.GetAddressOf());
  context->PSSetSamplers(0, 1, s.point.GetAddressOf());
  context->PSSetConstantBuffers(1, 1, s.ao_constants.GetAddressOf());
  context->OMSetRenderTargets(1, s.ao_target.GetAddressOf(), nullptr);
  RunDraw(ao::OnAmbientOcclusionDraw, ao_draw, draw, &posted);

  auto& bounce_runtime = bounce::internal::runtime;
  bounce_runtime.settings = {.strength = 1.f, .radius = 3.f, .thickness = 0.5f, .steps = 4.f, .slices = 2.f, .scale = 2.f, .history = 0.9f,
                             .frame = static_cast<float>(frame % 64), .units_per_metre = 1.f};
  ++bounce_runtime.frame;
  bounce_runtime.display_width = s.width;
  bounce_runtime.display_height = s.height;
  bounce_runtime.denoise = true;
  // Directional Light Bounce in frame 3 (its SH set made there: restored and compared, SHOULD 4).
  bounce_runtime.directional = bounce::internal::DIRECTIONAL_BUILT && frame >= 3;
  game_draw(s.sun_ps.Get());
  const std::array<ID3D11ShaderResourceView*, 4> gbuffer = {s.target_srv.Get(), s.target_srv.Get(), s.target_srv.Get(), s.depth_stencil_srv.Get()};
  context->PSSetShaderResources(0, 4, gbuffer.data());
  constexpr FLOAT LIGHT[4] = {0.1f, 0.2f, 0.3f, 1.f};
  context->ClearRenderTargetView(s.light.Get(), LIGHT);
  context->OMSetRenderTargets(1, s.light.GetAddressOf(), s.read_only_depth.Get());
  context->OMSetDepthStencilState(s.stencil_equal.Get(), 1);
  RunDraw(bounce::OnSunDraw, bounce::SunDraw{.standard = true}, draw, &posted);
  context->ClearState();
}

static bool SelfTest(const fs::path& folder) {
  // Dump two frames through pass_dump (as the game's presents would), then replay each.
  fs::create_directories(folder);
  const fs::path label = folder / "self";
  std::error_code ignored;
  fs::remove_all(label, ignored);
  dump::internal::Start(folder);
  {
    const std::unique_lock lock(dump::internal::state.mutex);
    dump::internal::Arm("3 self");
  }
  const Synthetic synthetic = MakeSynthetic(7);
  // One frame in the dump's queue at a time: a 4K frame (~2.5 GB) passes pass_dump's 2 GB backlog, which skips the next
  // frame's start (12-04 GPU run: 2 of 3 frames), and two queued held ~5 GB of RAM.
  const auto drained = [] {
    for (int wait = 0; wait < 1200; ++wait) {
      {
        const std::unique_lock lock(dump::internal::state.queue_mutex);
        if (dump::internal::state.queued_bytes == 0) return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  };
  for (int frame = 1; frame <= 3; ++frame) {
    drained();
    dump::internal::Present(context.Get());  // starts this frame (an empty one the last presents started: dropped)
    RunSynthetic(synthetic, frame);
    dump::internal::Present(context.Get());  // closes it
    dump::internal::Present(context.Get());  // reads it into the queue
  }
  for (int present = 0; present < 3; ++present) dump::internal::Present(context.Get());  // closes 3, reads all
  std::vector<fs::path> frames;
  for (int wait = 0; wait < 600 && frames.size() < 3; ++wait) {
    frames.clear();
    if (fs::exists(label)) {
      for (const auto& entry : fs::directory_iterator(label)) {
        if (fs::exists(entry.path() / "done.txt")) frames.push_back(entry.path());
      }
    }
    if (frames.size() < 3) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  CHECK(dump::internal::Stop(60000));
  CHECK(frames.size() == 3);
  std::ranges::sort(frames);
  bool all = !frames.empty();
  // --debug-layer: this process's stored messages printed after each step, under a line naming the step.
  const auto debug_messages = [](const std::string& step) {
    if (info_queue && info_queue->GetNumStoredMessages() != 0) {
      std::printf("self test: debug layer messages after %s\n", step.c_str());
    }
    PrintDebugMessages();
  };
  debug_messages("the dump of its frames");
  // This exe again in a new process (no module state carried over; --synthetic-ao: its frames' AO shader, and --warp as
  // this one), its output into `log`: whether it ended within 5 minutes (else it is ended), its exit code, what it printed.
  // Under --debug-layer each run but --time's takes it too, its "debug" CORRUPTION / ERROR lines counted as this one's.
  struct ChildRun {
    bool finished = false;
    DWORD exit_code = 0;
    std::string printed;
  };
  const auto run = [](std::vector<std::string> arguments, const fs::path& log) {
    const bool debug_layer = info_queue && arguments[0] != "--time";
    arguments.emplace_back("--synthetic-ao");
    if (debug_layer) {
      arguments.emplace_back("--debug-layer");
    }
    std::array<wchar_t, MAX_PATH> own = {};
    GetModuleFileNameW(nullptr, own.data(), MAX_PATH);
    std::wstring command = std::format(L"\"{}\"", own.data());
    for (const auto& argument : arguments) command += std::format(L" \"{}\"", fs::path(argument).wstring());
    ChildRun result;
    SECURITY_ATTRIBUTES inherited = {.nLength = sizeof(inherited), .bInheritHandle = TRUE};
    HANDLE output = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherited, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output == INVALID_HANDLE_VALUE) {
      std::printf("self test: %s could not be made (%lu)\n", log.string().c_str(), GetLastError());
      return result;
    }
    STARTUPINFOW startup = {.cb = sizeof(startup), .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = output, .hStdError = output};
    PROCESS_INFORMATION process = {};
    if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process)) {
      result.finished = WaitForSingleObject(process.hProcess, 5 * 60 * 1000) == WAIT_OBJECT_0;
      if (!result.finished) {
        TerminateProcess(process.hProcess, 3);
        WaitForSingleObject(process.hProcess, 10000);
      }
      GetExitCodeProcess(process.hProcess, &result.exit_code);
      CloseHandle(process.hThread);
      CloseHandle(process.hProcess);
    } else {
      std::printf("self test: CreateProcess failed (%lu)\n", GetLastError());
    }
    CloseHandle(output);
    const auto printed = ReadFile(log);
    result.printed.assign(printed.begin(), printed.end());
    if (debug_layer) {
      for (const char* severity : {"  debug CORRUPTION #", "  debug ERROR #"}) {
        for (size_t found = result.printed.find(severity); found != std::string::npos; found = result.printed.find(severity, found + 1)) {
          ++debug_errors;
        }
      }
    }
    return result;
  };
  size_t soft_unbound_controls = 0;  // frames that ran the soft pass's unbound CONTROL (pcss2 N2)
  for (const auto& path : frames) {
    Frame frame;
    CHECK(LoadFrame(path, &frame));
    // Every module's event is there, in order, with its names; uses.tsv has its marks' rows.
    std::vector<std::string> names;
    for (const auto& event : frame.manifest["events"]) names.push_back(event["name"]);
    // The light draws march last frame's records: from the second frame on.
    std::vector<std::string> expected_names = {"sss.compute", "ssr.build", "ssr.resolve", "ao_filter.filter", "ao.draw", "bounce.sun_draw"};
    if (path != frames.front()) expected_names.insert(expected_names.begin() + 1, "sss.lights");
    CHECK(names == expected_names);
    const auto uses = ReadFile(path / "uses.tsv");
    const std::string uses_text(uses.begin(), uses.end());
    CHECK(uses_text.find("\tsss_setup\tuav\tu0:0\t") != std::string::npos && uses_text.find("\tssr_resolve\tsrv\tt2:0\t") != std::string::npos);
    // An event of the frame by name (null: none) and its index (the controls change a copy of the frame's).
    const auto index_of = [&](const std::string& name) {
      size_t index = 0;
      for (const auto& event : frame.manifest["events"]) {
        if (event["name"] == name) return index;
        ++index;
      }
      return SIZE_MAX;
    };
    if (std::ranges::any_of(expected_names, [&](const std::string& name) { return index_of(name) == SIZE_MAX; })) {
      CHECK(!"an event is missing");
      continue;
    }
    // SSR's depth is a depth-stencil texture (the R24G8 case): its copy keeps the binding, and Exact replays it.
    const Copy* ssr_depth = Find(frame, *FindEvent(frame, "ssr.build"), "before", "ssr.depth");
    CHECK(ssr_depth != nullptr && (ssr_depth->desc["BindFlags"].get<UINT>() & D3D11_BIND_DEPTH_STENCIL) != 0
          && ssr_depth->desc["Format"].get<int>() == DXGI_FORMAT_R24G8_TYPELESS);
    std::printf("self test: %s (%zu copies)\n", path.string().c_str(), frame.copies.size());
    // The first frame's replay with the bound-shader log (3.6, S6): ao.draw's ao_bitmask line carries the CRC of
    // __ao_bitmask's bytes (5.3).
    log_shaders = path == frames.front();
    shader_log_lines.clear();
    all = Exact(frame, path / "replay_out", {}) && all;
    if (log_shaders) {
      const std::span<const uint8_t> bitmask(__ao_bitmask);
      const std::string bitmask_crc = std::format("ps 0x{:08X}", renodx::utils::hash::ComputeCRC32(bitmask.data(), bitmask.size()));
      const bool logged = std::ranges::any_of(shader_log_lines, [&](const std::string& line) {
        return line.starts_with("shaders ao.draw#") && line.find(" ao_bitmask: ") != std::string::npos && line.ends_with(bitmask_crc);
      });
      std::printf("self test: CONTROL the shader log's ao_bitmask line with %s: %s (%zu lines)\n", bitmask_crc.c_str(), logged ? "seen" : "NOT SEEN",
                  shader_log_lines.size());
      CHECK(logged);
      CHECK(std::ranges::none_of(shader_log_lines, [](const std::string& line) { return line.find('?') != std::string::npos; }));
    }
    log_shaders = false;
    // The replay against its own outputs (the --against path, its race maps the same): equal.
    all = Exact(frame, {}, path / "replay_out") && all;
    // --only equivalence (M3, SHOULD 1): each event alone in a new process of this exe (no module state but its own
    // set-up's) against all of them together (their outputs, byte for byte, and its verdict). This process's frame and
    // race map let go meanwhile (each run loads its own: 4K's two side by side were 24 GB), the frame then loaded again.
    frame = {};
    race_map.count.Reset();
    race_map.count_uav.Reset();
    race_map.tuples = {};
    race_map.tuples_uavs = {};
    race_map.width = 0;
    race_map.height = 0;
    context->ClearState();
    context->Flush();
    for (const auto& name : expected_names) {
      std::vector<std::string> alone_arguments = {"--exact", path.string(), "--only", name, "--against", (path / "replay_out").string()};
      if (race_map.loaded) {
        alone_arguments.insert(alone_arguments.end(), {"--race-map", race_map.folder.string()});
      }
      const auto alone = run(alone_arguments, path / std::format("only_{}.txt", name));
      std::printf("self test: --only %s alone (a new process) against all together: %s\n", name.c_str(),
                  alone.finished ? std::format("exit {}", alone.exit_code).c_str() : "no exit in 5 minutes");
      if (!alone.finished || alone.exit_code != 0) {
        std::printf("%s", alone.printed.c_str());
        CHECK(!"--only alone differs from all together");
      }
    }
    CHECK(LoadFrame(path, &frame));

    // The draw events' controls (5.3, each must DIFFER or fire), the event's verdict line FAIL with the one rule each
    // breaks (MUST 3): the second replay against a first with one byte of ao.raw flipped; ao.raw's dumped after with one
    // byte flipped; a base file missing or one byte short under --against (MUST 2).
    const std::string ao_label = std::format("ao.draw#{}", FindEvent(frame, "ao.draw")->at("index").get<int>());
    const auto verdict_of = [&](const Frame& replayed_frame, const fs::path& against) {
      std::map<std::string, std::vector<std::string>> verdicts;
      CHECK(!Exact(replayed_frame, {}, against, &verdicts));
      return verdicts[ao_label];
    };
    only_events = {"ao.draw"};
    {
      std::printf("self test: CONTROL flipped ao.raw byte (the second replay against it)\n");
      flipped_output = "ao.raw";
      const auto broken = verdict_of(frame, {});
      flipped_output.clear();
      CHECK(broken == std::vector<std::string>{"the second replay: ao.raw"});
    }
    {
      std::printf("self test: CONTROL the host objects dropped before the second replay (R-090)\n");
      drop_host_objects = true;
      const auto broken = verdict_of(frame, {});
      drop_host_objects = false;
      CHECK(broken == std::vector<std::string>{"the second replay: host objects"});
    }
    {
      std::printf("self test: CONTROL ao.raw's dumped after one byte off (the dump compare)\n");
      Frame changed = frame;
      json& ao_event = changed.manifest["events"][index_of("ao.draw")];
      // A copy of its own: pass_dump keeps equal bytes once, so the blob may be another output's too.
      const int index = ao_event["after"]["ao.raw"];
      changed.copies.push_back(changed.copies[static_cast<size_t>(index)]);
      changed.copies.back().subresources[0].data[0] ^= 1;
      ao_event["after"]["ao.raw"] = changed.copies.size() - 1;
      CHECK(verdict_of(changed, {}) == std::vector<std::string>{"the dump's afters"});
    }
    {
      // Copies of this frame's ao.draw outputs under <frame>\doctored\<kind>\, ao.raw's file removed or one byte short.
      const auto doctored = [&](const char* kind) {
        const fs::path base = path / "doctored" / kind;
        fs::remove_all(base, ignored);
        fs::create_directories(base);
        fs::copy(path / "replay_out" / ao_label, base / ao_label, fs::copy_options::recursive);
        return base;
      };
      std::printf("self test: CONTROL --against base without ao.raw.0.bin\n");
      const fs::path missing = doctored("missing");
      CHECK(fs::remove(missing / ao_label / "ao.raw.0.bin"));
      CHECK(verdict_of(frame, missing) == std::vector<std::string>{"--against: ao.raw.0.bin missing"});
      std::printf("self test: CONTROL --against base with ao.raw.0.bin one byte short\n");
      const fs::path short_base = doctored("short");
      const fs::path short_file = short_base / ao_label / "ao.raw.0.bin";
      fs::resize_file(short_file, fs::file_size(short_file) - 1);
      CHECK(verdict_of(frame, short_base) == std::vector<std::string>{"--against"});
    }
    only_events.clear();
    {
      // MUST 2: a short or empty one (an --against file; Read's own failures stop the run) or an extra subresource differs.
      const Copy& raw = *Find(frame, *FindEvent(frame, "ao.draw"), "after", "ao.raw");
      std::vector<std::vector<uint8_t>> read;
      for (const auto& subresource : raw.subresources) read.push_back(subresource.data);
      CHECK(Compare(read, raw).bytes == 0);
      auto one_short = read;
      one_short[0].pop_back();
      CHECK(Compare(one_short, raw).bytes == 1);
      auto unmapped = read;
      unmapped[0].clear();
      CHECK(Compare(unmapped, raw).bytes == raw.subresources[0].data.size());
      CHECK(Compare({}, raw).bytes > raw.subresources[0].data.size());
      auto extra = read;
      extra.emplace_back();
      CHECK(Compare(extra, raw).bytes == 1);
      std::printf("  CONTROL short / failed readbacks: %zu / %zu / %zu / %zu bytes apart\n", Compare(one_short, raw).bytes, Compare(unmapped, raw).bytes,
                  Compare({}, raw).bytes, Compare(extra, raw).bytes);
    }
    {
      // SHOULD 6: a module before sharing a native id with a host binding it is not unified with refuses the event.
      Frame changed = frame;
      json& ao_event = changed.manifest["events"][index_of("ao.draw")];
      const int raw_index = ao_event["before"]["ao.raw"];
      const int host_index = ao_event["host"]["ps"]["srv"][0][1];
      changed.copies.push_back(changed.copies[static_cast<size_t>(raw_index)]);
      changed.copies.back().id = changed.copies[static_cast<size_t>(host_index)].id;
      ao_event["before"]["ao.raw"] = changed.copies.size() - 1;
      Kept kept;
      const auto refused = Replay(changed, ao_event, &kept, false);
      CHECK(!refused.replayed && refused.why.starts_with("ao.raw shares"));
      std::printf("  CONTROL ao.raw on a host binding's id: %s\n", refused.replayed ? "replayed" : refused.why.c_str());
    }
    {
      // The host's s0 reaches the pass. It reads the depth at pixel centres, where a filter changes nothing: both runs have the
      // camera's g_vpos_texel_offset (c28.x) a quarter of a pixel on, so between them only the filter differs.
      Frame changed = frame;
      json& ao_event = changed.manifest["events"][index_of("ao.draw")];
      bool offset = false;
      for (auto& item : ao_event["host"]["ps"]["cb"]) {
        if (item[0] != 0) continue;
        changed.copies.push_back(changed.copies[item[1].get<size_t>()]);
        changed.copies.back().id = "0xcafe";
        constexpr float QUARTER = 0.25f;
        std::memcpy(changed.copies.back().subresources[0].data.data() + (size_t{28} * 16), &QUARTER, sizeof(QUARTER));
        item[1] = changed.copies.size() - 1;
        offset = true;
      }
      CHECK(offset);
      Copy raw = *Find(changed, ao_event, "after", "ao.raw");
      const auto read_raw = [&] {
        Kept kept;
        const auto replayed = Replay(changed, ao_event, &kept, false);
        CHECK(replayed.replayed);
        const auto found = std::ranges::find(replayed.outputs, "ao.raw", &Outputs::value_type::first);
        return (found != replayed.outputs.end()) ? Read(found->second, raw) : std::vector<std::vector<uint8_t>>{};
      };
      const auto with_point = read_raw();
      CHECK(with_point.size() == raw.subresources.size());
      for (size_t sub = 0; sub < with_point.size(); ++sub) raw.subresources[sub].data = with_point[sub];
      const auto again = Compare(read_raw(), raw).bytes;
      bool point = false;
      for (auto& item : ao_event["host"]["ps"]["sampler"]) {
        if (item[0] != 0 || item[1][0] != D3D11_FILTER_MIN_MAG_MIP_POINT) continue;
        item[1][0] = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        point = true;
      }
      CHECK(point);
      const auto linear = Compare(read_raw(), raw).bytes;
      std::printf("  CONTROL host s0 between pixels: point again %zu bytes apart (must be 0), linear %zu (must differ)\n", again, linear);
      CHECK(again == 0 && linear != 0);
    }
    {
      // R-090's key parts on a changed copy (the frame's objects kept from the runs above): another host VS's bytes make
      // a new VS and layout (code_of), a host t0 copy of another id a new view over its own resource (view_of).
      Frame changed = frame;
      json& ao_event = changed.manifest["events"][index_of("ao.draw")];
      const int vs_index = ao_event["host"]["vs"]["shader"];
      changed.copies.push_back(changed.copies[static_cast<size_t>(vs_index)]);
      changed.copies.back().subresources[0].data =
          Compile(std::format("struct Out {{ {} }}; Out main(float2 position : POSITION) {{ Out o; o.position = float4(position, 0.f, 1.f);"
                              " o.uv = position * float2(0.5f, -0.5f) + 0.5f; o.uv1 = o.uv.yx; return o; }}",
                              SYNTHETIC_INTERPOLANTS),
                  "vs_5_0");
      ao_event["host"]["vs"]["shader"] = changed.copies.size() - 1;
      Kept kept;
      size_t made_before = host_objects_made;
      CHECK(Replay(changed, ao_event, &kept, false).replayed);
      std::printf("  CONTROL host VS of other bytes: %zu host objects made (VS + layout: 2)\n", host_objects_made - made_before);
      CHECK(host_objects_made - made_before == 2);
      const int t0_index = ao_event["host"]["ps"]["srv"][0][1];
      changed.copies.push_back(changed.copies[static_cast<size_t>(t0_index)]);
      changed.copies.back().id = "0xdead";
      changed.copies.back().subresources[0].data[2] ^= 0x40;
      ao_event["host"]["ps"]["srv"][0][1] = changed.copies.size() - 1;
      made_before = host_objects_made;
      CHECK(Replay(changed, ao_event, &kept, false).replayed);
      std::printf("  CONTROL host t0 of another resource: %zu host objects made (its view: 1)\n", host_objects_made - made_before);
      CHECK(host_objects_made - made_before == 1);
    }
    {
      Frame changed = frame;
      json& bounce_event = changed.manifest["events"][index_of("bounce.sun_draw")];
      // A copy of its own: the blob may be shared with bounce.constants (pass_dump keeps equal bytes once).
      const int index = bounce_event["bytes"]["bounce.constants_prepare"];
      changed.copies.push_back(changed.copies[static_cast<size_t>(index)]);
      changed.copies.back().subresources[0].data[0] ^= 1;
      bounce_event["bytes"]["bounce.constants_prepare"] = changed.copies.size() - 1;
      Kept kept;
      const auto voided = Replay(changed, bounce_event, &kept, false);
      CHECK(voided.replayed && voided.mismatches.size() == 1 && voided.mismatches[0].starts_with("bounce.constants_prepare: word 0"));
      std::printf("  CONTROL changed bounce.constants_prepare byte: constant bytes differ: %s\n", voided.mismatches.empty() ? "not seen" : voided.mismatches[0].c_str());
    }
    {
      // A recording of another LightBounceConstants size (16 bytes short: ag_1204's 80 against 96) is refused by name.
      Frame changed = frame;
      json& bounce_event = changed.manifest["events"][index_of("bounce.sun_draw")];
      const int index = bounce_event["bytes"]["bounce.constants"];
      changed.copies.push_back(changed.copies[static_cast<size_t>(index)]);
      changed.copies.back().subresources[0].data.resize(sizeof(LightBounceConstants) - 16);
      bounce_event["bytes"]["bounce.constants"] = changed.copies.size() - 1;
      Kept kept;
      const auto refused = Replay(changed, bounce_event, &kept, false);
      CHECK(!refused.replayed && refused.why.starts_with("constant buffer size changed"));
      std::printf("  CONTROL bounce.constants 16 bytes short: %s\n", refused.why.c_str());
      // --older reads it, the fields it lacks at their defaults.
      accept_older = true;
      Kept older_kept;
      const auto older = Replay(changed, bounce_event, &older_kept, false);
      accept_older = false;
      CHECK(older.replayed && older.mismatches.empty());
    }

    // --case (3.5, 5.3): the AO one direction step (ao.raw DIFFERS from the dump), a branch key reached (Temporal off: no
    // ao_resolve, reached), the M4 negative control (bounce.apply_per_pixel on a single-sampled light: UNJUDGED, its
    // verdict line too), a key that is no field's (refused).
    {
      const json& ao_event = *FindEvent(frame, "ao.draw");
      const json& bounce_event = *FindEvent(frame, "bounce.sun_draw");
      Kept kept;
      settings_override = {{"ao", {{"ssao_directions", 2.f}}}};
      const auto stepped = Replay(frame, ao_event, &kept, false);
      CHECK(stepped.replayed && stepped.mismatches.empty() && stepped.unreached.empty());
      CHECK(!Check("CONTROL AO one direction step", frame, ao_event, stepped, [&](const std::string& name) {
        return (name == "ao.raw") ? Find(frame, ao_event, "after", name) : nullptr;
      }, nullptr));
      settings_override = {{"ao", {{"ssao_temporal", 0.f}}}};
      const auto still = Replay(frame, ao_event, &kept, false);
      std::printf("  case ao.ssao_temporal 0: %s, branch %s\n", still.unreached.empty() ? "reached" : still.unreached[0].c_str(), still.branch.c_str());
      CHECK(still.replayed && still.unreached.empty() && std::ranges::find(still.passes, "ao_resolve") == still.passes.end());
      settings_override = {{"ao", {{"ssao_nothing", 1.f}}}};
      const auto unknown = Replay(frame, ao_event, &kept, false);
      CHECK(!unknown.replayed && unknown.why.starts_with("case ao.ssao_nothing"));
      settings_override = {{"bounce", {{"apply_per_pixel", 1}}}};
      const auto unreached = Replay(frame, bounce_event, &kept, false);
      std::printf("  CONTROL case bounce.apply_per_pixel 1: %s\n", unreached.unreached.empty() ? "reached" : unreached.unreached[0].c_str());
      CHECK(unreached.unreached == std::vector<std::string>{"case bounce.apply_per_pixel: branch not reached"});
      only_events = {"bounce.sun_draw"};
      std::map<std::string, std::vector<std::string>> verdicts;
      CHECK(!Exact(frame, {}, {}, &verdicts));
      CHECK(verdicts[std::format("bounce.sun_draw#{}", bounce_event["index"].get<int>())]
            == std::vector<std::string>{"UNJUDGED: case bounce.apply_per_pixel: branch not reached"});
      only_events.clear();
      settings_override = json();
    }
    // Torch and Fire Shadows "All" and its range are in the lights' constants (b9's last row): with either changed they differ
    // from the dump's; the same case at the dump's own values does not.
    if (const json* lights_event = FindEvent(frame, "sss.lights"); lights_event != nullptr && lights::EVERY_LIGHT) {
      const auto constants_equal = [&](const char* what, const json& values) {
        Kept kept;
        settings_override = {{"lights", values}};
        const auto replayed = Replay(frame, *lights_event, &kept, false);
        settings_override = json();
        CHECK(replayed.replayed && replayed.unreached.empty());
        return Check(what, frame, *lights_event, replayed, [&](const std::string& name) {
          return (name == "sss.lights_constants") ? Find(frame, *lights_event, "after", name) : nullptr;
        }, nullptr);
      };
      CHECK(constants_equal("case lights at the dump's values", {{"lights_every", true}, {"light_range", 1000.f}}));
      CHECK(!constants_equal("CONTROL case lights.lights_every off", {{"lights_every", false}}));
      CHECK(!constants_equal("CONTROL case lights.light_range 900", {{"light_range", 900.f}}));
    }
    // --chain 2 (3.5, S10) on the last frame (Directional Light Bounce on there): run 2 twice byte equal, its outputs
    // written, then equal against themselves.
    if (path == frames.back()) {
      chain_length = 2;
      only_events = {"ao.draw", "bounce.sun_draw"};
      std::printf("self test: --chain 2\n");
      CHECK(Exact(frame, path / "chain_out", {}));
      CHECK(fs::exists(path / "chain_out" / std::format("ao.draw#{}~2", FindEvent(frame, "ao.draw")->at("index").get<int>())));
      CHECK(Exact(frame, {}, path / "chain_out"));
      chain_length = 1;
      only_events.clear();
    }

    // Controls (each must fail): Bend with half its samples (sss.compute's outputs differ: --settings' path, no byte check;
    // 4 fewer of 120 moved no byte at 4K, 12-07, with w1_d11_1207's exe too),
    // and a constant byte changed (the pass must not run: void).
    const json& sss_event = *FindEvent(frame, "sss.compute");
    sss::Settings settings = {};
    const auto settings_bytes = Bytes(frame, sss_event, "sss.settings_cpu");
    std::memcpy(&settings, settings_bytes.data(), sizeof(settings));
    settings_override = {{"sss", {{"samples", settings.samples * 0.5f}}}};
    {
      Kept kept;
      const auto fewer = Replay(frame, sss_event, &kept, false);
      const bool control = Check("CONTROL fewer samples", frame, sss_event, fewer, [&](const std::string& name) { return Find(frame, sss_event, "after", name); }, nullptr);
      CHECK(!control);
    }
    settings_override = json();
    {
      Frame changed = frame;
      const json& resolve_event = changed.manifest["events"][index_of("ssr.resolve")];
      const int index = resolve_event["bytes"]["ssr.resolve_settings"];
      changed.copies[static_cast<size_t>(index)].subresources[0].data[0] ^= 1;
      Kept kept;
      const auto voided = Replay(changed, resolve_event, &kept, false);
      CHECK(voided.replayed && voided.mismatches.size() == 1 && voided.mismatches[0].starts_with("ssr.resolve_settings: word 0"));
      std::printf("  CONTROL changed constant byte: %s\n", voided.mismatches.empty() ? "not seen" : voided.mismatches[0].c_str());
    }
    {
      // The second real-build replay against a first one with one byte flipped at a pixel no race touches (the race-map
      // build's race set skipped, as Exact skips it): it must differ, in that output alone.
      RaceResult race;
      if (race_map.loaded) {
        Kept race_kept;
        auto racing = Replay(frame, sss_event, &race_kept, true);
        CHECK(racing.replayed);
        race = std::move(racing.race);
      }
      Kept kept;
      const auto replayed = Replay(frame, sss_event, &kept, false);
      auto first = Snapshot(frame, sss_event, replayed);
      const auto occlusion = first.find("sss.occlusion");
      const bool flippable = occlusion != first.end() && !occlusion->second.subresources.empty() && !occlusion->second.subresources[0].data.empty();
      CHECK(flippable && race_map.loaded);
      // R8: a byte a pixel.
      size_t byte = 0;
      while (byte < race.count.size() && race.Raced(byte)) ++byte;
      // sss.soft one byte flipped outside SoftReach's mask too (the frame whose soft read its own penumbra: the mask must
      // not hide a pixel outside it).
      std::vector<std::string> expected = {"sss.occlusion"};
      if (const auto soft = first.find("sss.soft"); soft != first.end() && !soft->second.subresources.empty()) {
        const RaceResult reach = (replayed.soft_reach_radius > 0.f) ? SoftReach(race, soft->second, replayed) : RaceResult();
        size_t soft_byte = 0;
        while (soft_byte < reach.count.size() && reach.Raced(soft_byte)) ++soft_byte;
        if (soft_byte < soft->second.subresources[0].data.size()) {
          soft->second.subresources[0].data[soft_byte] ^= 1;
          expected.emplace_back("sss.soft");
        }
      }
      if (flippable && byte < occlusion->second.subresources[0].data.size()) {
        occlusion->second.subresources[0].data[byte] ^= 1;
        CHECK(ReplayAgain("CONTROL flipped byte", frame, sss_event, race, first, {}) == expected);
      }
      // pcss2 N2: the PCSS soft pass replayed with its camera (b0) or its sun (b1) unbound must differ on sss.soft from the
      // dump's (outside SoftReach's mask where it read its own penumbra): the pass reads both. A frame whose smoothing is
      // Softness's blur (no sun disk) reads neither: not run there; some frame must run it.
      if (const Copy* soft_after = Find(frame, sss_event, "after", "sss.soft"); sss::SOFT_READS_SUN && soft_after != nullptr && !replayed.soft_read_sun) {
        std::printf("  CONTROL the soft pass with b0 / b1 unbound: not run (this frame's smoothing is Softness's blur)\n");
      } else if (sss::SOFT_READS_SUN && soft_after != nullptr) {
        ++soft_unbound_controls;
        for (const int slot : {0, 1}) {
          soft_unbound_slot = slot;
          Kept unbound_kept;
          const auto unbound = Replay(frame, sss_event, &unbound_kept, false);
          soft_unbound_slot = -1;
          const auto output = std::ranges::find(unbound.outputs, std::string("sss.soft"), &Outputs::value_type::first);
          CHECK(unbound.replayed && output != unbound.outputs.end() && output->second != nullptr);
          const bool reached = unbound.soft_reach_radius > 0.f;
          const RaceResult reach = reached ? SoftReach(race, *soft_after, unbound) : RaceResult();
          const Compared apart = Compare(Read(output->second, *soft_after), *soft_after, reached ? &reach : nullptr);
          std::printf("  CONTROL the soft pass with b%d unbound: sss.soft %zu bytes apart from the dump's (must differ)\n", slot, apart.bytes);
          CHECK(apart.bytes != 0);
        }
      }
    }
    debug_messages(path.filename().string());
  }
  std::printf("self test: the soft pass's unbound CONTROL ran on %zu frames (some must, with the PCSS form)\n", soft_unbound_controls);
  CHECK(!sss::SOFT_READS_SUN || soft_unbound_controls > 0);

  // The shader log's control (5.3, S6): each of its 12 hooked calls seen with every bound shader's CRC known (this test
  // issues each draw and dispatch kind itself, each right after a Flush and again after a draw: both body versions,
  // each call logged exactly once), the same objects installed again write nothing, and a second device adds no
  // detour (the same d3d11.dll bodies), its calls not recursing. Every call valid under the debug layer and of no work
  // (no vertices, no indirect counts: the log needs the calls, not their output): the vertex shader reads no input
  // layout, DrawAuto reads a stream-output buffer never written (0 bytes filled), bound for it alone (d2rc3_1208: the
  // control's earlier POSITION input without a layout and DrawAuto without that buffer failed the debug layer).
  {
    const auto vs = Compile(std::format("struct Out {{ {} }}; Out main(uint vertex : SV_VertexID) {{ Out o; o.position = float4(vertex, 0.f, 0.f, 1.f);"
                                        " o.uv = vertex; o.uv1 = vertex; return o; }}",
                                        SYNTHETIC_INTERPOLANTS),
                            "vs_5_0");
    const auto cs = Compile("[numthreads(1, 1, 1)] void main() {}", "cs_5_0");
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11ComputeShader> compute;
    device->CreateVertexShader(vs.data(), vs.size(), nullptr, vertex.GetAddressOf());
    const auto ps = Compile(SYNTHETIC_AO_SHADER, "ps_5_0");
    device->CreatePixelShader(ps.data(), ps.size(), nullptr, pixel.GetAddressOf());
    device->CreateComputeShader(cs.data(), cs.size(), nullptr, compute.GetAddressOf());
    constexpr std::array<uint32_t, 5> ARGUMENTS = {};
    const D3D11_BUFFER_DESC arguments_desc = {.ByteWidth = sizeof(ARGUMENTS), .Usage = D3D11_USAGE_DEFAULT, .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS};
    const D3D11_SUBRESOURCE_DATA arguments_data = {ARGUMENTS.data(), 0, 0};
    ComPtr<ID3D11Buffer> arguments;
    device->CreateBuffer(&arguments_desc, &arguments_data, arguments.GetAddressOf());
    constexpr std::array<uint16_t, 3> INDICES = {0, 1, 2};
    const D3D11_BUFFER_DESC indices_desc = {.ByteWidth = sizeof(INDICES), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_INDEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA indices_data = {INDICES.data(), 0, 0};
    ComPtr<ID3D11Buffer> indices;
    device->CreateBuffer(&indices_desc, &indices_data, indices.GetAddressOf());
    const D3D11_BUFFER_DESC streamed_desc = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_STREAM_OUTPUT};
    ComPtr<ID3D11Buffer> streamed;
    device->CreateBuffer(&streamed_desc, nullptr, streamed.GetAddressOf());
    context->ClearState();
    context->VSSetShader(vertex.Get(), nullptr, 0);
    context->PSSetShader(pixel.Get(), nullptr, 0);
    context->CSSetShader(compute.Get(), nullptr, 0);
    context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto before = shader_log_calls;
    for (const bool flushed : {true, false}) {
      if (flushed) context->Flush();
      context->Draw(0, 0);
      if (flushed) context->Flush();
      context->DrawIndexed(0, 0, 0);
      if (flushed) context->Flush();
      context->DrawInstanced(0, 1, 0, 0);
      if (flushed) context->Flush();
      context->DrawIndexedInstanced(0, 1, 0, 0, 0);
      if (flushed) context->Flush();
      const UINT stride = 16;
      const UINT offset = 0;
      context->IASetVertexBuffers(0, 1, streamed.GetAddressOf(), &stride, &offset);
      context->DrawAuto();
      ID3D11Buffer* const no_buffer = nullptr;
      context->IASetVertexBuffers(0, 1, &no_buffer, &stride, &offset);
      if (flushed) context->Flush();
      context->DrawInstancedIndirect(arguments.Get(), 0);
      if (flushed) context->Flush();
      context->DrawIndexedInstancedIndirect(arguments.Get(), 0);
      if (flushed) context->Flush();
      context->Dispatch(1, 1, 1);
      if (flushed) context->Flush();
      context->DispatchIndirect(arguments.Get(), 0);
    }
    context->ClearState();
    debug_messages("the shader log control's calls");
    for (size_t index = 0; index < SHADER_LOG_SLOTS.size(); ++index) {
      const auto& [slot, call] = SHADER_LOG_SLOTS[index];
      const size_t calls = shader_log_calls[call] - (before.contains(call) ? before.at(call) : 0);
      std::printf("  shader log: %s (slot %zu) %zu calls with known shaders%s\n", call, slot, shader_log_calls[call],
                  (index < 3) ? "" : std::format(", {} of this control's 2 ({} bodies)", calls, shader_log_bodies[index].size()).c_str());
      CHECK(shader_log_calls[call] > 0 && (index < 3 || calls == 2));
    }
    const auto table = shader_log_originals;
    const auto again = InstallShaderLog(device.Get(), context.Get());
    std::printf("  CONTROL the same objects installed again: %s written, the table %s\n", again ? std::to_string(*again).c_str() : "REFUSED",
                (shader_log_originals == table) ? "unchanged" : "CHANGED");
    CHECK(again == 0 && shader_log_originals == table);
    ComPtr<ID3D11Device> second;
    ComPtr<ID3D11DeviceContext> second_context;
    constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
    // Under --debug-layer the second device has it too: the debug layer's bodies are other functions than d3d11's
    // (the control's "no new detour" holds for the same kind of device), and its messages count as the first's.
    CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (info_queue ? D3D11_CREATE_DEVICE_DEBUG : 0), &LEVEL, 1,
                                      D3D11_SDK_VERSION, second.GetAddressOf(), nullptr, second_context.GetAddressOf())));
    if (second) {
      const ComPtr<ID3D11InfoQueue> first_queue = info_queue;
      if (first_queue) {
        CHECK(SUCCEEDED(second.As(&info_queue)));
        std::array<D3D11_MESSAGE_SEVERITY, 2> quiet = {D3D11_MESSAGE_SEVERITY_INFO, D3D11_MESSAGE_SEVERITY_MESSAGE};
        D3D11_INFO_QUEUE_FILTER filter = {.DenyList = {.NumSeverities = static_cast<UINT>(quiet.size()), .pSeverityList = quiet.data()}};
        info_queue->PushStorageFilter(&filter);
      }
      const size_t detours = shader_log_detours.size();
      const auto second_written = InstallShaderLog(second.Get(), second_context.Get());
      ComPtr<ID3D11VertexShader> second_vertex;
      second->CreateVertexShader(vs.data(), vs.size(), nullptr, second_vertex.GetAddressOf());
      second_context->VSSetShader(second_vertex.Get(), nullptr, 0);
      second_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      const size_t draws = shader_log_calls["Draw"];
      second_context->Draw(0, 0);
      if (first_queue) {
        debug_messages("the second device's calls");
        info_queue = first_queue;
      }
      // Every table this exe saw (both devices'): no original is a hook (else a call would recurse), and the first
      // device's tables keep the originals they had.
      bool hook_kept = false;
      for (const auto& [vtable, slots] : shader_log_originals) {
        for (const auto& [slot, original] : slots) {
          for (void* hook : {reinterpret_cast<void*>(&CreateShaderHook<12>), reinterpret_cast<void*>(&CreateShaderHook<15>), reinterpret_cast<void*>(&CreateShaderHook<18>)}) {
            hook_kept = hook_kept || original == hook;
          }
        }
      }
      bool first_kept = true;
      for (const auto& [vtable, slots] : table) first_kept = first_kept && shader_log_originals.at(vtable) == slots;
      std::printf("  CONTROL a second device: %zu tables (%zu before), the first's originals %s, a hook kept as an original: %s, %zu new detours, its Draw "
                  "logged once: %s\n",
                  shader_log_originals.size(), table.size(), first_kept ? "kept" : "CHANGED", hook_kept ? "YES" : "no", shader_log_detours.size() - detours,
                  (shader_log_calls["Draw"] == draws + 1) ? "yes" : "NO");
      CHECK(second_written.has_value() && first_kept && !hook_kept && shader_log_detours.size() == detours && shader_log_calls["Draw"] == draws + 1
            && shader_crcs.contains(second_vertex.Get()));
    }
  }

  // This exe's own checks in new processes, on the last frame: --time in two lifetimes (the second with --resident and
  // --settle) gives every event its row, each draw-hosted event its own-pass rows and its host row, the S11 sum held (no
  // void row), the same row names both times (6.2); --only / --skip names that are no event's exit 2 (SHOULD 5); a name
  // the frame lacks is printed.
  if (!frames.empty()) {
    const fs::path& last = frames.back();
    Frame frame;
    CHECK(LoadFrame(last, &frame));
    frame.copies.clear();  // the manifest alone from here on: the runs below load their own
    std::vector<json> blocks;
    for (const bool resident : {false, true}) {
      std::vector<std::string> time_arguments = {"--time", "1", last.string(), "--out", (last / std::format("time_{}.json", resident ? "resident" : "upload")).string()};
      if (resident) {
        time_arguments.insert(time_arguments.end(), {"--resident", "--settle"});
      }
      const auto timed = run(time_arguments, last / std::format("time_{}.txt", resident ? "resident" : "upload"));
      std::printf("self test: --time 1%s (a new process): %s\n", resident ? " --resident --settle" : "",
                  timed.finished ? std::format("exit {}", timed.exit_code).c_str() : "no exit in 5 minutes");
      CHECK(timed.finished && timed.exit_code == 0 && timed.printed.find("void") == std::string::npos);
      blocks.push_back(json::parse(std::ifstream(time_arguments[4]), nullptr, false));
      const json& block = blocks.back();
      CHECK(block.is_object() && block.contains("rows") && block.value("compute_restores", "") == (resident ? "resident" : "upload")
            && block.value("settle", !resident) == resident);
      if (!block.is_object() || !block.contains("rows")) continue;
      for (const auto& event : frame.manifest["events"]) {
        const std::string name = event["name"];
        const std::string event_label = std::format("{}#{}", name, event["index"].get<int>());
        CHECK(block.at("rows").contains(event_label));
        if (std::ranges::find(DRAW_HOSTED, name) == DRAW_HOSTED.end()) continue;
        size_t own_rows = 0;
        for (const auto& item : block.at("rows").items()) {
          own_rows += (item.key().starts_with(event_label + "/") && item.key() != event_label + "/host") ? 1 : 0;
        }
        std::printf("  %s: %zu own-pass rows%s\n", event_label.c_str(), own_rows, block.at("rows").contains(event_label + "/host") ? " and its host row" : "");
        CHECK(own_rows > 0 && block.at("rows").contains(event_label + "/host"));
      }
    }
    const auto row_names = [](const json& block) {
      std::vector<std::string> names;
      if (block.is_object() && block.contains("rows")) {
        for (const auto& item : block.at("rows").items()) names.push_back(item.key());
      }
      return names;
    };
    CHECK(blocks.size() == 2 && !row_names(blocks[0]).empty() && row_names(blocks[0]) == row_names(blocks[1]));
    for (const char* option : {"--only", "--skip"}) {
      const auto unknown = run({"--exact", last.string(), option, "ao.drawn"}, last / std::format("unknown{}.txt", option));
      std::printf("self test: %s ao.drawn (no event's name, a new process): %s\n", option,
                  unknown.finished ? std::format("exit {}", unknown.exit_code).c_str() : "no exit in 5 minutes");
      CHECK(unknown.finished && unknown.exit_code == 2 && unknown.printed.find("ao.drawn: no event's name") != std::string::npos);
    }
    const auto lacking = run({"--exact", frames.front().string(), "--only", "sss.lights"}, last / "only_lacking.txt");
    CHECK(lacking.finished && lacking.printed.find("--only sss.lights: not in this frame") != std::string::npos);
    // R-076: a copy of the last frame whose first blob's name has no size refuses the frame (stoull threw on one).
    const fs::path unnamed = folder / "doctored_blob_name";
    fs::remove_all(unnamed, ignored);
    // Every blob hard-linked (4K: no 1.2 GB copy), so only the renamed name can refuse it.
    fs::create_directories(unnamed / "blobs");
    for (const auto& entry : fs::directory_iterator(last / "blobs")) {
      fs::create_hard_link(entry.path(), unnamed / "blobs" / entry.path().filename());
    }
    fs::copy_file(last / "done.txt", unnamed / "done.txt");
    json manifest = frame.manifest;
    for (auto& copy : manifest["copies"]) {
      if (copy["subresources"].empty()) continue;
      std::string& blob = copy["subresources"][0]["blob"].get_ref<std::string&>();
      if (blob.empty()) continue;
      fs::rename(unnamed / "blobs" / blob, unnamed / "blobs" / "no_size.bin");
      blob = "no_size.bin";
      break;
    }
    std::ofstream(unnamed / "manifest.json") << manifest.dump();
    Frame doctored;
    const bool loaded = LoadFrame(unnamed, &doctored);
    std::printf("self test: CONTROL a blob name without its size: %s\n", loaded ? "loaded" : "refused");
    CHECK(!loaded);
    fs::remove_all(unnamed, ignored);
  }
  debug_messages("its last checks");
  if (info_queue) {
    // g1_d2_job.ps1 reads this line.
    std::printf("self test: debug layer (hardware): %zu ERROR / CORRUPTION (this process and its runs)\n", debug_errors);
    CHECK(debug_errors == 0);
  }
  CHECK(all);
  return failures == 0;
}

// ---- Main -------------------------------------------------------------------------------------------------------------

#include "./replay_arms.hpp"
#include "./replay_draws.hpp"

int main(int argc, char** argv) {
  std::vector<std::string> arguments(argv + 1, argv + argc);
  const auto option = [&](const char* name) -> std::string {
    const auto found = std::ranges::find(arguments, name);
    return (found == arguments.end() || found + 1 == arguments.end()) ? std::string() : *(found + 1);
  };
  if (std::ranges::find(arguments, "--profile") != arguments.end()) {
    std::vector<std::wstring> exes = {L"attila64.exe", L"Attila.exe"};
    for (auto name = std::ranges::find(arguments, "--profile") + 1; name != arguments.end() && !name->starts_with("--"); ++name) {
      exes.push_back(fs::path(*name).wstring());
    }
    wchar_t own[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, own, MAX_PATH);
    exes.push_back(fs::path(own).filename().wstring());
    Profile(exes);
    return 0;
  }
  // --skip / --only: each name one of the events this build knows (a typo would else skip or ask nothing, silently).
  for (const auto& [key, events] : {std::pair{"--skip", &skipped_events}, std::pair{"--only", &only_events}}) {
    for (std::string list = option(key); !list.empty();) {
      const size_t comma = list.find(',');
      const std::string name = list.substr(0, comma);
      if (std::ranges::find(COMPUTE_EVENTS, name) == COMPUTE_EVENTS.end() && std::ranges::find(DRAW_HOSTED, name) == DRAW_HOSTED.end()
          && std::ranges::find(NOT_REPLAYED, name) == NOT_REPLAYED.end()) {
        std::printf("%s %s: no event's name (refused)\n", key, name.c_str());
        return 2;
      }
      events->push_back(name);
      list = ((comma == std::string::npos) ? std::string() : list.substr(comma + 1));
    }
  }
  resident_compute = std::ranges::find(arguments, "--resident") != arguments.end();
  accept_older = std::ranges::find(arguments, "--older") != arguments.end();
  if (const auto chain = option("--chain"); !chain.empty()) {
    if (chain != "2") {
      std::printf("--chain %s: only 2 (refused)\n", chain.c_str());
      return 2;
    }
    chain_length = 2;
  }
  // --case: one --settings item, a file or the JSON itself (3.5). Not JSON is refused, never thrown: Windows
  // PowerShell 5.1 strips a native argument's double quotes, and the uncaught parse error ended the 12-08 gq 23 h0
  // controls in a fail-fast (0xC0000409) with nothing printed.
  if (const auto item = option("--case"); !item.empty()) {
    settings_override = item.starts_with("{") ? json::parse(item, nullptr, false) : json::parse(std::ifstream(item), nullptr, false);
    if (settings_override.is_discarded()) {
      std::printf("--case %s: not JSON (refused)\n", item.c_str());
      return 2;
    }
  }
  settle = std::ranges::find(arguments, "--settle") != arguments.end();
  settings_fault = std::ranges::find(arguments, "--settings-fault") != arguments.end();
  log_shaders = std::ranges::find(arguments, "--log-shaders") != arguments.end();
  crumbs = std::ranges::find(arguments, "--crumbs") != arguments.end();
  const bool debug_layer = std::ranges::find(arguments, "--debug-layer") != arguments.end();
  for (const auto& [flag, on] : {std::pair{"--log-shaders", log_shaders}, std::pair{"--crumbs", crumbs}, std::pair{"--debug-layer", debug_layer}}) {
    if (on && (!option("--time").empty() || !option("--arms").empty())) {
      std::printf("%s: never with --time / --arms (its CPU time between draws)\n", flag);
      return 2;
    }
  }
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (debug_layer ? D3D11_CREATE_DEVICE_DEBUG : 0), &LEVEL, 1,
                               D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("no D3D11 device%s\n", (debug_layer ? " (--debug-layer: the Graphics Tools' SDK layers installed?)" : ""));
    return 2;
  }
  if (debug_layer) {
    if (FAILED(device.As(&info_queue))) {
      std::printf("--debug-layer: no ID3D11InfoQueue (refused)\n");
      return 2;
    }
    // Errors, warnings and corruption only, none dropped.
    std::array<D3D11_MESSAGE_SEVERITY, 2> quiet = {D3D11_MESSAGE_SEVERITY_INFO, D3D11_MESSAGE_SEVERITY_MESSAGE};
    D3D11_INFO_QUEUE_FILTER filter = {.DenyList = {.NumSeverities = static_cast<UINT>(quiet.size()), .pSeverityList = quiet.data()}};
    info_queue->PushStorageFilter(&filter);
    info_queue->SetMessageCountLimit(UINT64_MAX);
  }
  // Right after the device, before any shader exists, so every create is seen (3.6); --crumbs' pass changes are the
  // hooks' too.
  if (log_shaders || crumbs || !option("--self-test").empty()) {
    const auto installing = std::chrono::steady_clock::now();
    if (!InstallShaderLog(device.Get(), context.Get())) return 2;
    if (crumbs) {
      crumb_trail = {.event = "startup", .pass = "the shader log's probe draw", .run = 1, .since = installing};
      Crumb("");
      crumb_trail.event.clear();
    }
  }
  if (const auto csos = option("--race-map"); !csos.empty() && !LoadRaceMap(csos)) return 2;
  if (std::ranges::find(arguments, "--synthetic-ao") != arguments.end()) {
    const auto code = Compile(SYNTHETIC_AO_SHADER, "ps_5_0");
    ao_draw.shader_hash = renodx::utils::hash::ComputeCRC32(code.data(), code.size());
  }
  if (const auto folder = option("--self-test"); !folder.empty()) {
    const bool passed = SelfTest(folder);
    std::printf("%s (%d failures)\n", passed ? "PASS" : "FAILED", failures);
    return passed ? 0 : 1;
  }
  if (const auto folder = option("--draws-self-test"); !folder.empty()) {
    const bool passed = draws::SelfTest(folder);
    std::printf("%s (%d failures)\n", passed ? "PASS" : "FAILED", failures);
    return passed ? 0 : 1;
  }
  if (const auto path = option("--draws"); !path.empty()) {
    Frame frame;
    if (!LoadFrame(path, &frame, true)) return 1;
    return draws::Judge(frame) ? 0 : 1;
  }
  if (const auto path = option("--exact"); !path.empty()) {
    Frame frame;
    if (!LoadFrame(path, &frame)) return 1;
    const bool all = Exact(frame, option("--out"), option("--against"));
    PrintDebugMessages();
    return all ? 0 : 1;
  }
  if (const auto n = option("--arms"); !n.empty()) {
    const auto found = std::ranges::find(arguments, "--arms");
    Frame frame;
    if (found + 2 >= arguments.end() || !LoadFrame(*(found + 2), &frame)) return 1;
    return arms::Run(&frame, std::stoi(n), option("--out"), option("--composite"), option("--direct")) ? 0 : 1;
  }
  if (const auto n = option("--time"); !n.empty()) {
    const auto found = std::ranges::find(arguments, "--time");
    Frame frame;
    if (found + 2 >= arguments.end() || !LoadFrame(*(found + 2), &frame)) return 1;
    if (const auto matrix = option("--settings"); !matrix.empty()) {
      settings_override = json::parse(std::ifstream(matrix)).at(0);
    }
    return Time(frame, std::stoi(n), option("--out")) ? 0 : 1;
  }
  if (const auto matrix = option("--settings"); !matrix.empty()) {
    const auto found = std::ranges::find(arguments, "--settings");
    Frame frame;
    if (found + 2 >= arguments.end() || !LoadFrame(*(found + 2), &frame)) return 1;
    // Each case's outputs into <out>\<case>\ (no constant-byte check, and the dump's afters shown, not counted: the
    // settings changed them); with --against <the other exe's out>, each case against its own there (counted).
    const std::string against = option("--against");
    bool all = true;
    for (const auto& item : json::parse(std::ifstream(matrix))) {
      settings_override = item;
      const std::string name = item["name"];
      std::printf("case %s\n", name.c_str());
      const bool equal = Exact(frame, fs::path(option("--out")) / name, against.empty() ? fs::path() : fs::path(against) / name);
      all = all && (against.empty() || equal);
    }
    return all ? 0 : 1;
  }
  std::printf("usage: replay.exe --self-test <folder: its own dumps go there> | --exact <frame> | --time <n> <frame> --out <file>"
              " | --settings <matrix> <frame> --out <dir> | --profile; each but --profile with [--race-map <race_map_s%u>]"
              " (the header has every option)\n", RACE_SLOTS);
  return 2;
}
