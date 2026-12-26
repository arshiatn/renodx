/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * AMD FSR Ray Regeneration in the helper (dlaa_helper/rrg_marker.hpp, rrg_place.hpp, rrg_d3d12.hpp and rt_rrg_*.hlsl; R-2413)
 * against a stand-in for AMD's loader (mock.cpp). Every word a dispatch carries is compared with the drawn frame, not with the
 * code that wrote it: the camera from its own axes, the jitter measured from the positions. No AMD code of the denoiser runs.
 *   driver.exe <folder> [cell ...]   folder: the mock, the compiled passes; cells: names below, none: all but the children
 *   driver.exe child <folder> <marker> <session> <frames>   one helper's life; its mock's plan in RENODX_RRG_MOCK
 *   cell recorded: the self-check on <folder>\recordings.tiles (recording.py)
 *   driver.exe removed <folder>      a device given back and made again
 * Exit code 0: every line PASS.
 */

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <directxpackedvector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rrg_d3d12.hpp"
#include "../tw_device.hpp"
#include "./mock.hpp"

using namespace twattila::dlaa_helper;
using Microsoft::WRL::ComPtr;

namespace {

int failures = 0;
std::string skipped;                 // the cells that judged nothing, for the last line
std::atomic<bool> throwing = false;  // the stand-in throws as AMD's code does (MOCK_THROWS)
std::filesystem::path folder;

void Line(bool good, const std::string& text) {
  failures += (good ? 0 : 1);
  std::printf("%s %s\n", (good ? "PASS" : "FAIL"), text.c_str());
  // A changed copy is caught by its first failure (run.ps1 -Mutants).
  if (!good && GetEnvironmentVariableA("RENODX_RRG_FIRST_FAILURE", nullptr, 0) != 0) TerminateProcess(GetCurrentProcess(), 1);
}

// What nobody catches ends the helper (terminate, abort), on whichever thread: a failed line while the stand-in throws. At any other time it
// stays a crash, which counts for nothing.
void Aborted(int /*signal*/) {
  if (!throwing) return;
  std::printf("FAIL what AMD's code throws ends the helper: nobody caught it\n");
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), 1);
}

// What went wrong in a run, by name.
using Faults = std::map<std::string, uint32_t>;
std::string Told(const Faults& faults) {
  std::string text;
  for (const auto& [name, count] : faults) text += std::format("{}{} x{}", (text.empty() ? "" : "; "), name, count);
  return (text.empty() ? "no fault" : text);
}

// ---- the places' states and the marker, without a card ----

RrgFrame Frame(uint32_t frame) { return {.frame = frame, .asked = true, .ready = true}; }

// The frames shown of `frames`, each check answered with `check`; an answer comes two frames later, as a readback's.
uint32_t Play(RrgPlace* place, uint32_t* frame, uint32_t frames, const RrgCheck& check, bool* refused) {
  std::vector<std::pair<uint32_t, bool>> due;
  uint32_t window = 0;
  uint32_t shown = 0;
  for (uint32_t index = 0; index < frames; ++index) {
    const RrgDecision decision = place->Begin(Frame(++*frame));
    shown += (decision.show ? 1 : 0);
    window = (decision.check_first ? 1 : window + (decision.check ? 1 : 0));
    if (decision.check_last) due.push_back({*frame + 2, window > 1});
    if (!due.empty() && due.front().first == *frame) {
      if (place->Checked(check, due.front().second)) {
        *refused = true;
        return shown;
      }
      due.erase(due.begin());
    }
  }
  return shown;
}

void PlaceCells() {
  const RrgCheck good = {.enough = true};
  const RrgCheck bad = {.broken = true, .why = "black"};
  const RrgCheck dark = {};
  const auto run = Play;
  {
    RrgPlace place;
    uint32_t frame = 10;
    RrgDecision decision = place.Begin({.frame = frame, .asked = false, .ready = true});
    Line(place.State() == RrgState::OFF && !decision.dispatch && !decision.show, "place: the row elsewhere = OFF");
    decision = place.Begin({.frame = ++frame, .asked = true});
    Line(place.State() == RrgState::MAKING && !decision.dispatch, "place: asked, no context yet = MAKING");
    decision = place.Begin(Frame(++frame));
    Line(place.State() == RrgState::WARM && decision.dispatch && decision.reset && !decision.show && decision.check_first, "place: ready = WARM, with a reset, unseen, checked");
    decision = place.Begin(Frame(++frame));
    Line(decision.dispatch && !decision.reset && decision.check && !decision.check_first && !decision.changed, "place: the next frame goes on");
    decision = place.Begin(Frame(frame += 2));
    Line(decision.reset, "place: a skipped frame = a reset");
    RrgFrame cut = Frame(++frame);
    cut.cut = true;
    Line(place.Begin(cut).reset, "place: a cut = a reset");
  }
  {
    RrgPlace place;
    uint32_t frame = 0;
    bool refused = false;
    const uint32_t shown = run(&place, &frame, 11, good, &refused);
    Line(place.State() == RrgState::SHOWN && shown == 1 && !refused, std::format("place: a good check = SHOWN from the next request on ({} shown of 11)", shown));
    RrgFrame blind = Frame(++frame);
    blind.on_nrd = true;
    RrgDecision decision = place.Begin(blind);
    Line(!decision.show && decision.changed && !decision.dispatch && place.State() == RrgState::SHOWN, "place: a frame without guides = NRD for it");
    decision = place.Begin(Frame(++frame));
    Line(decision.show && decision.changed && decision.reset, "place: the next one is AMD's again, with a reset");
    decision = place.Begin({.frame = ++frame, .asked = false, .ready = true});
    Line(place.State() == RrgState::OFF && decision.changed && !decision.show, "place: the row moved = OFF in the same request");
    decision = place.Begin(Frame(++frame));
    Line(place.State() == RrgState::WARM && !decision.show, "place: the row back = WARM, not SHOWN");
  }
  {
    RrgPlace place;
    uint32_t frame = 0;
    bool refused = false;
    const uint32_t shown = run(&place, &frame, 60, bad, &refused);
    Line(refused && shown == 0, std::format("place: a broken picture is never shown (refused after {} frames)", frame));
  }
  {
    RrgPlace place;
    uint32_t frame = 0;
    bool refused = false;
    run(&place, &frame, 100, good, &refused);
    const uint32_t from = frame;
    run(&place, &frame, 60, bad, &refused);
    Line(refused && frame - from <= 24, std::format("place: broken once shown = refused within 24 frames ({})", frame - from));
  }
  {
    RrgPlace place;
    uint32_t frame = 0;
    bool refused = false;
    const uint32_t shown = run(&place, &frame, 90, dark, &refused);
    Line(place.State() == RrgState::SHOWN && !refused && shown < 31, std::format("place: too dark to check = shown after 60 frames ({} of 90)", shown));
  }
  {
    RrgPlace place;
    place.Begin(Frame(1));
    place.Failed();
    Line(place.State() == RrgState::REFUSED && !place.Begin({.frame = 2, .asked = true, .refused = true}).dispatch, "place: a failed dispatch = REFUSED");
    place.Begin(Frame(3));
    place.Skipped();
    Line(place.Begin(Frame(4)).reset, "place: a frame another place spoiled = a reset");
  }
  // A single broken check is not enough, whichever way it falls.
  {
    RrgPlace place;
    uint32_t frame = 0;
    bool refused = false;
    run(&place, &frame, 11, good, &refused);
    place.Checked(bad, false);
    run(&place, &frame, 60, good, &refused);
    Line(place.State() == RrgState::SHOWN && !refused, "place: one broken frame, then good ones = stays");
  }
}

// The self-check on recorded battles (recording.py's file: what this frame's picture gives each tile, as rays and denoised).
struct Recorded {
  std::array<char, 32> name;
  std::array<uint32_t, 2> size;
  std::array<std::array<RrgTile, size_t{2} * RRG_TILES>, 4> places;  // TRACE, BOUNCE, REFLECT with the game's environment and without
};

constexpr uint32_t RECORDED_FRAMES = 8;

// The numbers the check began with, for the rows beside the new ones: 256 tiles, half full, a light from 1/100 of the mean on.
bool FirstForm(const RrgTile* tiles, uint32_t signals, const std::array<uint32_t, 2>& size, bool* enough) {
  const uint32_t tile_pixels = ((size[0] + RRG_TILES_X - 1) / RRG_TILES_X) * ((size[1] + RRG_TILES_Y - 1) / RRG_TILES_Y) * RECORDED_FRAMES;
  const std::array<uint32_t, 2> parts = RrgSignals(signals);
  bool broken = false;
  *enough = true;
  for (size_t part = 0; part < parts.size(); ++part) {
    if (parts[part] == 0) continue;
    const RrgTile* first = tiles + (part * RRG_TILES);
    double input = 0.;
    double pixels = 0.;
    for (size_t index = 0; index < RRG_TILES; ++index) {
      input += first[index].input_sum;
      pixels += first[index].pixels;
    }
    const double lit_from = (RrgIsShare(parts[part]) ? 0.2 : 0.01 * input / std::max(pixels, 1.));
    uint32_t lit = 0;
    uint32_t black = 0;
    for (size_t index = 0; index < RRG_TILES; ++index) {
      if (first[index].pixels == 0 || first[index].pixels * 2 < tile_pixels) continue;
      const double mean = first[index].input_sum / static_cast<double>(first[index].pixels);
      if (!(mean > 0.) || mean < lit_from) continue;
      ++lit;
      black += (first[index].output_sum < 0.01 * first[index].input_sum ? 1 : 0);
    }
    broken = broken || (lit >= 256 && black * 10 >= lit * 9);
    *enough = *enough && lit >= 256;
  }
  return broken;
}

void RecordedCells() {
  const std::filesystem::path path = folder / L"recordings.tiles";
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    std::printf("SKIPPED recorded: no recordings.tiles in the test's folder (recording.py makes it)\n");
    skipped += ", recorded SKIPPED";
    return;
  }
  const auto recorded = std::make_unique<Recorded>();
  const std::array<std::pair<const char*, uint32_t>, 4> places = {{{"sun and ambient", RRG_SIGNAL_DOMINANT_LIGHT | RRG_SIGNAL_AMBIENT_OCCLUSION},
                                                                   {"bounce", RRG_SIGNAL_INDIRECT_DIFFUSE},
                                                                   {"reflections", RRG_SIGNAL_INDIRECT_SPECULAR | RRG_SIGNAL_SPECULAR_OCCLUSION},
                                                                   {"reflections, the light alone", RRG_SIGNAL_INDIRECT_SPECULAR}}};
  uint32_t files = 0;
  uint32_t first_missed = 0;
  while (file.read(reinterpret_cast<char*>(recorded.get()), sizeof(Recorded))) {
    ++files;
    for (size_t place = 0; place < places.size(); ++place) {
      const auto& [name, signals] = places[place];
      const auto& tiles = recorded->places[place];
      // What the game would see of a picture that stays as it is.
      const auto told = [&](const auto& picture, uint32_t* shown_from, bool* refused) {
        const RrgCheck check = RrgJudge(picture.data(), signals, recorded->size, RECORDED_FRAMES);
        RrgPlace game;
        uint32_t frame = 0;
        *refused = false;
        const uint32_t shown = Play(&game, &frame, 80, check, refused);
        *shown_from = (shown == 0 ? 0 : 81 - shown);
        return check;
      };
      // Too few tiles with anything in them (a low camera over matte ground: no reflections): shown unchecked after 60 frames.
      const uint32_t tile_pixels = ((recorded->size[0] + RRG_TILES_X - 1) / RRG_TILES_X) * ((recorded->size[1] + RRG_TILES_Y - 1) / RRG_TILES_Y) * RECORDED_FRAMES;
      const auto nothing = [&](size_t part) {
        return std::count_if(tiles.begin() + static_cast<std::ptrdiff_t>(part * RRG_TILES), tiles.begin() + static_cast<std::ptrdiff_t>((part + 1) * RRG_TILES),
                             [&](const RrgTile& tile) { return tile.pixels * 8 >= tile_pixels && tile.input_sum > 0.f; }) < 16;
      };
      uint32_t from = 0;
      bool refused = false;
      bool first_enough = false;
      const RrgCheck good = told(tiles, &from, &refused);
      const bool first_alarm = FirstForm(tiles.data(), signals, recorded->size, &first_enough);
      const bool unseen = nothing(0) || (RrgSignals(signals)[1] != 0 && nothing(1));
      Line(!good.broken && good.enough == !unseen && !refused && from != 0 && from <= (unseen ? 64 : 12),
           std::format("recorded {}, {}: a good picture is shown from frame {} {}(first numbers: {}{})", recorded->name.data(), name, from, good.why, (first_enough ? "from frame 12" : "from frame 64"),
                       (first_alarm ? ", a false alarm" : "")));
      const std::array<uint32_t, 2> parts = RrgSignals(signals);
      for (size_t part = 0; part < parts.size(); ++part) {
        if (parts[part] == 0) continue;
        auto black = tiles;
        for (size_t index = part * RRG_TILES; index < (part + 1) * RRG_TILES; ++index) black[index].output_sum = 0.f;
        told(black, &from, &refused);
        const bool first_seen = FirstForm(black.data(), signals, recorded->size, &first_enough);
        if (nothing(part)) {
          Line(!refused, std::format("recorded {}, {}, signal {}: nothing to see", recorded->name.data(), name, part + 1));
          continue;
        }
        first_missed += (first_seen ? 0 : 1);
        Line(refused && from == 0, std::format("recorded {}, {}, signal {} black: never shown (first numbers: {})", recorded->name.data(), name, part + 1, (first_seen ? "seen too" : "NOT seen")));
      }
    }
  }
  Line(files != 0 && first_missed != 0, std::format("recorded: {} files; the first numbers miss {} black pictures", files, first_missed));
}

void MarkerCells(const std::filesystem::path& folder) {
  const std::filesystem::path path = folder / L"cells.mark";
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
  // A helper's life: opens, does `inside`, and is gone without another word.
  struct Life {
    RrgStep verdict = RrgStep::NONE;
    bool load_stopped = false;
  };
  const auto live = [&](uint64_t session, const std::function<void(RrgMarker*)>& inside, uint64_t driver = 1, uint64_t helper = 1) {
    RrgMarker marker;
    std::string error;
    if (!marker.Open(path, driver, helper, session, &error)) Line(false, "marker: " + error);
    const Life life = {.verdict = marker.Verdict(), .load_stopped = marker.LoadStopped()};
    if (inside) inside(&marker);
    return life;
  };
  const auto raise = [](RrgStep step) { return [step](RrgMarker* marker) { marker->Raise(step); }; };
  live(1, {});
  Line(live(1, raise(RrgStep::LOAD)).verdict == RrgStep::NONE, "marker: a new file says nothing");
  bool held = true;
  for (int start = 0; start < 3; ++start) {
    const Life life = live(1 + start, [](RrgMarker* marker) { marker->Forgive(); });
    held = held && life.load_stopped && life.verdict == RrgStep::LOAD;
  }
  Line(held, "marker: a stop while loading stands, three starts and the row moved each time");
  Line(!live(9, {}, 2).load_stopped, "marker: another driver tries it again");
  live(9, raise(RrgStep::QUERY), 2);
  Line(live(9, {}, 2).load_stopped, "marker: a stop in the query stands too");
  Line(live(10, {}, 2, 2).verdict == RrgStep::NONE, "marker: another helper tries it again");
  live(11, [](RrgMarker* marker) {
    marker->Raise(RrgStep::CREATE);
    marker->Raise(RrgStep::DISPATCH);
  }, 2, 2);
  Line(live(11, {}, 2, 2).verdict == RrgStep::CREATE, "marker: a start beside a frame, the game alive = the start");
  Line(live(12, [](RrgMarker* marker) { marker->Forgive(); }, 2, 2).verdict == RrgStep::CREATE, "marker: it stands at the next start");
  Line(live(12, {}, 2, 2).verdict == RrgStep::NONE, "marker: the row moved = forgiven");
  live(20, raise(RrgStep::DISPATCH), 2, 2);
  Line(live(21, raise(RrgStep::DISPATCH), 2, 2).verdict == RrgStep::NONE, "marker: a frame with the game gone too = perhaps a kill");
  Line(live(22, {}, 2, 2).verdict == RrgStep::DISPATCH, "marker: twice in a row = the verdict");
  live(22, [](RrgMarker* marker) { marker->Forgive(); }, 2, 2);
  live(23, raise(RrgStep::DISPATCH), 2, 2);
  live(24, {}, 2, 2);
  live(25, raise(RrgStep::DISPATCH), 2, 2);
  Line(live(26, {}, 2, 2).verdict == RrgStep::NONE, "marker: an ordinary run between = not in a row");
  live(26, raise(RrgStep::DISPATCH), 2, 2);
  Line(live(26, {}, 2, 2).verdict == RrgStep::DISPATCH, "marker: a frame with the game alive = the verdict at once");
  live(27, [](RrgMarker* marker) {
    marker->Forgive();
    marker->Raise(RrgStep::DISPATCH);
    marker->Raise(RrgStep::FIRST_FRAMES);
  }, 2, 2);
  Line(live(27, [](RrgMarker* marker) { marker->Forgive(); }, 2, 2).verdict == RrgStep::FIRST_FRAMES, "marker: the first frames with the game alive count at once");
  uint64_t run = 100;
  for (const RrgStep step : {RrgStep::LOAD, RrgStep::QUERY, RrgStep::CONFIGURE, RrgStep::CREATE, RrgStep::FIRST_FRAMES, RrgStep::DISPATCH, RrgStep::DESTROY}) {
    const char* name = RRG_STEP_NAMES[static_cast<size_t>(step)];
    std::filesystem::remove(path, ignored);  // Forgive leaves a stop while loading
    live(++run, raise(step), 2, 2);
    Line(live(++run, raise(step), 2, 2).verdict == RrgStep::NONE, std::format("marker: {} with the game gone too = perhaps a kill", name));
    Line(live(++run, [](RrgMarker* marker) { marker->Forgive(); }, 2, 2).verdict == step, std::format("marker: {}, twice in a row = the verdict", name));
    std::filesystem::remove(path, ignored);
    live(++run, [&](RrgMarker* marker) {
      marker->Raise(step);
      RrgMarker::Faulted();
    }, 2, 2);
    Line(live(++run, {}, 2, 2).verdict == step, std::format("marker: a fault of the helper in {} = the verdict at the game's next run", name));
    std::filesystem::remove(path, ignored);
    live(++run, raise(step), 2, 2);
    Line(live(run, [](RrgMarker* marker) { marker->Forgive(); }, 2, 2).verdict == step, std::format("marker: {} with the game alive = the verdict at once", name));
  }
  live(29, [](RrgMarker* marker) {
    marker->Raise(RrgStep::DESTROY);
    marker->Lower(RrgStep::DESTROY);
  }, 2, 2);
  Line(live(30, {}, 2, 2).verdict == RrgStep::NONE, "marker: a call that came back says nothing");
  live(31, raise(RrgStep::CREATE), 2, 2);
  RrgMarker::EndedOrdinarily(path);
  Line(live(32, {}, 2, 2).verdict == RrgStep::NONE, "marker: ended by the add-on during a start = nothing");
  bool first = true;
  bool second = false;
  live(33, [&](RrgMarker* marker) {
    first = marker->Lost(false, 7);
    second = marker->Lost(false, 7);
  }, 2, 2);
  RrgMarker::EndedOrdinarily(path);
  Line(!first && second && live(34, [](RrgMarker* marker) { marker->Forgive(); }, 2, 2).verdict == RrgStep::SCENE_LOST, "marker: the second lost scene counts, an ordinary end keeps it");
  bool at_once = false;
  live(35, [&](RrgMarker* marker) { at_once = marker->Lost(true, 7); }, 3, 3);
  Line(at_once, "marker: a scene lost in the first frames counts at once");
  for (const char* rubbish : {"", "short", "0123456789012345678901234567890123456789012345678901234567890123", "012345678901234567890123456789012345678901234567890123456789012345678901234567890123"}) {
    std::ofstream(path, std::ios::binary) << rubbish;
    const Life life = live(40, {}, 3, 3);
    Line(life.verdict == RrgStep::NONE && std::filesystem::file_size(path) == sizeof(RrgMarkerFile), std::format("marker: {} bytes of rubbish = an empty one", std::strlen(rubbish)));
  }
}

// ---- the card ----

struct Vec {
  float x = 0.f;
  float y = 0.f;
  float z = 0.f;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(Vec a, Vec b) { return (a.x * b.x) + (a.y * b.y) + (a.z * b.z); }
Vec Cross(Vec a, Vec b) { return {(a.y * b.z) - (a.z * b.y), (a.z * b.x) - (a.x * b.z), (a.x * b.y) - (a.y * b.x)}; }
Vec Unit(Vec a) { return a * (1.f / std::sqrt(Dot(a, a))); }

struct Camera {
  Vec position;  // world units
  Vec right;
  Vec up;
  Vec forward;
  float x_scale = 1.f;
  float y_scale = 1.f;
  float near_plane = 0.1f;  // world units; z = near / w (reversed, no far plane)
  // clip = dot(position, row)
  [[nodiscard]] std::array<float, 16> Rows() const {
    const auto row = [&](Vec axis, float scale) { return std::array<float, 4>{axis.x * scale, axis.y * scale, axis.z * scale, -Dot(axis, position) * scale}; };
    const std::array<float, 4> x = row(right, x_scale);
    const std::array<float, 4> y = row(up, y_scale);
    const std::array<float, 4> w = row(forward, 1.f);
    return {x[0], x[1], x[2], x[3], y[0], y[1], y[2], y[3], 0.f, 0.f, 0.f, near_plane, w[0], w[1], w[2], w[3]};
  }
};

float Noise(uint32_t x, uint32_t y, uint32_t seed) {
  uint32_t value = (x * 0x9E3779B1u) ^ (y * 0x85EBCA77u) ^ (seed * 0xC2B2AE3Du);
  value = (value ^ (value >> 15)) * 0x2C1B3C6Du;
  value = (value ^ (value >> 12)) * 0x297A2D39u;
  return static_cast<float>((value ^ (value >> 15)) >> 8) / 16777216.f;
}
uint16_t Half(float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value); }
float FromHalf(uint16_t value) { return DirectX::PackedVector::XMConvertHalfToFloat(value); }

enum class Path : uint8_t { STILL, TURN, PAN, WALK };

// One run of one place.
struct Cell {
  std::string name;
  RrgPlaceKind kind = RrgPlaceKind::TRACE;
  uint32_t signals = RRG_SIGNAL_DOMINANT_LIGHT | RRG_SIGNAL_AMBIENT_OCCLUSION;
  uint32_t checkerboard = 0;  // TRACE's ambient; an even grid (a last odd column has no pair)
  std::array<uint32_t, 2> render = {320, 180};
  uint32_t scale = 1;
  float metres_per_unit = 1.f;
  uint32_t frames = 40;
  uint32_t cut_at = 0;
  Path path = Path::TURN;
  bool game_motion = false;
  RrgJitter jitter_mode = RrgJitter::PIXELS;
  float in_matrix = 0.f;  // the share of the jitter the camera registers hold, the rest is in the request's words
  bool view_down_z = false;
  bool from_eye = false;    // the positions are from the camera's place, as a bridge v43 add-on sends them
  bool few_smooth = false;  // REFLECT: a land battle's, 1 / 16 of the pixels hold the light
};

struct Texture {
  ComPtr<ID3D12Resource> resource;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  std::array<uint32_t, 2> size = {};
  uint32_t texel = 0;  // bytes
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  std::vector<uint8_t> data;
  template <typename T>
  T* As() { return reinterpret_cast<T*>(data.data()); }
  [[nodiscard]] RrgView View() const { return {.resource = resource.Get(), .format = format, .state = state}; }
};

class Card {
 public:
  static constexpr UINT SLOTS = RrgContext::SLOTS;
  static constexpr uint64_t SPACE = 64ull << 20;
  ComPtr<IDXGIAdapter1> adapter;
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12Fence> fence;
  ComPtr<ID3D12InfoQueue> told;
  uint64_t value = 0;
  struct Slot {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> upload;
    uint8_t* mapped = nullptr;
    uint64_t used = 0;
    uint64_t value = 0;
  };
  std::array<Slot, SLOTS> slots;

  bool Create(bool watched) {
    adapter = tw_test::Adapter();
    if (!adapter) return false;
    if (watched) {
      ComPtr<ID3D12Debug> debug;
      if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf())))) debug->EnableDebugLayer();
    }
    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(device.GetAddressOf())))) return false;
    device.As(&told);
    if (watched) std::printf("the debug layer %s\n", (told ? "watches" : "is not installed"));
    const D3D12_COMMAND_QUEUE_DESC desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(queue.GetAddressOf()))) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf())))) return false;
    for (Slot& slot : slots) {
      if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(slot.allocator.GetAddressOf())))) return false;
      if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr, IID_PPV_ARGS(slot.list.GetAddressOf())))) return false;
      slot.list->Close();
      slot.upload = Buffer(D3D12_HEAP_TYPE_UPLOAD, SPACE);
      if (!slot.upload || FAILED(slot.upload->Map(0, nullptr, reinterpret_cast<void**>(&slot.mapped)))) return false;
    }
    return true;
  }
  ComPtr<ID3D12Resource> Buffer(D3D12_HEAP_TYPE type, uint64_t bytes) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> buffer;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, (type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST), nullptr,
                                    IID_PPV_ARGS(buffer.GetAddressOf()));
    return buffer;
  }
  Texture Make(DXGI_FORMAT format, uint32_t texel, const std::array<uint32_t, 2>& size) {
    RrgTexture made;
    RrgMakeTexture(device.Get(), size, format, &made);
    Texture texture = {.resource = made.resource, .format = format, .size = size, .texel = texel};
    texture.data.resize(size_t{size[0]} * size[1] * texel);
    return texture;
  }
  void Wait(uint64_t until) {
    if (fence->GetCompletedValue() < until) fence->SetEventOnCompletion(until, nullptr);
  }
  Slot* Open(UINT index) {
    Slot* slot = &slots[index];
    Wait(slot->value);
    slot->allocator->Reset();
    slot->list->Reset(slot->allocator.Get(), nullptr);
    slot->used = 0;
    return slot;
  }
  // False: the list did not close, nothing ran.
  bool Submit(Slot* slot, uint64_t at) {
    if (FAILED(slot->list->Close())) return false;
    ID3D12CommandList* lists[] = {slot->list.Get()};
    queue->ExecuteCommandLists(1, lists);
    value = at;
    queue->Signal(fence.Get(), at);
    slot->value = at;
    return true;
  }
  static void Turn(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = resource, .StateBefore = from, .StateAfter = to}};
    list->ResourceBarrier(1, &barrier);
  }
  static D3D12_PLACED_SUBRESOURCE_FOOTPRINT Footprint(const Texture& texture, uint64_t offset) {
    return {.Offset = offset, .Footprint = {.Format = texture.format, .Width = texture.size[0], .Height = texture.size[1], .Depth = 1, .RowPitch = ((texture.size[0] * texture.texel) + 255) & ~255u}};
  }
  void Upload(Slot* slot, const Texture& texture) {
    const uint64_t offset = (slot->used + 511) & ~511ull;
    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = Footprint(texture, offset);
    for (uint32_t y = 0; y < texture.size[1]; ++y) {
      std::memcpy(slot->mapped + offset + (uint64_t{y} * footprint.Footprint.RowPitch), texture.data.data() + (size_t{y} * texture.size[0] * texture.texel), size_t{texture.size[0]} * texture.texel);
    }
    slot->used = offset + (uint64_t{footprint.Footprint.RowPitch} * texture.size[1]);
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = slot->upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = texture.resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    Turn(slot->list.Get(), texture.resource.Get(), texture.state, D3D12_RESOURCE_STATE_COPY_DEST);
    slot->list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Turn(slot->list.Get(), texture.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, texture.state);
  }
  void ReadBack(ID3D12GraphicsCommandList* list, const Texture& texture, ID3D12Resource* into) {
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = texture.resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = into, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = Footprint(texture, 0)};
    Turn(list, texture.resource.Get(), texture.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Turn(list, texture.resource.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, texture.state);
  }
};

struct Mock {
  MockState* state = nullptr;
  MockTrackFunction track = nullptr;
  MockForgetFunction forget = nullptr;
  bool Load(const std::filesystem::path& folder) {
    const HMODULE module = LoadLibraryExW((folder / L"amd_fidelityfx_loader_dx12.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (module == nullptr) return false;
    state = reinterpret_cast<MockStateFunction>(GetProcAddress(module, "RenodxMockState"))();
    track = reinterpret_cast<MockTrackFunction>(GetProcAddress(module, "RenodxMockTrack"));
    forget = reinterpret_cast<MockForgetFunction>(GetProcAddress(module, "RenodxMockForget"));
    return true;
  }
  void Start(const MockPlan& plan) const {
    forget();
    *state = {.plan = plan};
  }
};

Mock mock;
std::vector<std::string> recorded;                                 // the passes' order in one Record
std::function<void(ffxDispatchDescHeader*)> planted;               // a fault put into the chain
std::string dropped;                                               // a pass the order is told without
RrgTestHooks Hooks() {
  return {.state = [](ID3D12Resource* resource, D3D12_RESOURCE_STATES state) { mock.track(resource, state); },
          .pass = [](const char* name) { recorded.emplace_back(name); },
          .descs = [](ffxDispatchDescHeader* head) {
            if (planted) planted(head);
          }};
}

std::vector<uint8_t> ReadAll(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

struct Passes {
  std::array<std::vector<uint8_t>, RRG_PLACES> pack;
  std::array<std::vector<uint8_t>, RRG_PLACES> finish;
  std::vector<uint8_t> check;
  bool Load() {
    const std::array<const wchar_t*, RRG_PLACES> names = {L"trace", L"bounce", L"reflect", L"torches"};
    bool good = true;
    for (size_t place = 0; place < RRG_PLACES; ++place) {
      pack[place] = ReadAll(folder / (std::wstring(L"pack_") + names[place] + L".cso"));
      finish[place] = ReadAll(folder / (std::wstring(L"finish_") + names[place] + L".cso"));
      good = good && !pack[place].empty() && !finish[place].empty();
    }
    check = ReadAll(folder / L"check.cso");
    return good && !check.empty();
  }
  [[nodiscard]] RrgShaders Of(RrgPlaceKind kind) const {
    const auto code = [](const std::vector<uint8_t>& bytes) { return D3D12_SHADER_BYTECODE{bytes.data(), bytes.size()}; };
    return {.pack = code(pack[static_cast<size_t>(kind)]), .finish = code(finish[static_cast<size_t>(kind)]), .check = code(check)};
  }
};
Passes passes;

constexpr float SUN_HALF_ANGLE = 0.0047f;
const Vec TOWARD_SUN = Unit({0.4f, 0.8f, -0.3f});
constexpr std::array<float, 3> SUN_LIGHT = {3.f, 2.5f, 2.f};

// The scene: a ground with columns of 4 m squares in shadow, a wall, a ball and the sky, in metres; the camera's path.
class Stage {
 public:
  Cell cell;
  std::array<uint32_t, 2> grid = {};
  Camera camera;
  Camera last_camera;
  std::array<float, 2> jitter = {};
  std::array<float, 2> last_jitter = {};
  Texture positions, sun, normals, roughness, diffuse_albedo, specular_albedo, motion, first, second, written_first, written_second;
  bool second_written = false;
  Texture* first_result = nullptr;   // what the game reads
  Texture* second_result = nullptr;

  void Create(Card* card, const Cell& with) {
    cell = with;
    grid = {(cell.render[0] + cell.scale - 1) / cell.scale, (cell.render[1] + cell.scale - 1) / cell.scale};
    positions = card->Make(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, cell.render);
    sun = card->Make(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, {3, 1});
    normals = card->Make(DXGI_FORMAT_R16G16B16A16_FLOAT, 8, cell.render);
    roughness = card->Make(DXGI_FORMAT_R8_UNORM, 1, cell.render);
    diffuse_albedo = card->Make(DXGI_FORMAT_R8G8B8A8_UNORM, 4, cell.render);
    specular_albedo = card->Make(DXGI_FORMAT_R8G8B8A8_UNORM, 4, cell.render);
    motion = card->Make(DXGI_FORMAT_R16G16B16A16_FLOAT, 8, cell.render);
    switch (cell.kind) {
      case RrgPlaceKind::TRACE:
        first = card->Make(DXGI_FORMAT_R16G16_FLOAT, 4, grid);
        second = card->Make(DXGI_FORMAT_R8_UNORM, 1, grid);
        written_first = card->Make(DXGI_FORMAT_R8_UNORM, 1, grid);
        first_result = &written_first;
        second_result = &second;
        break;
      case RrgPlaceKind::BOUNCE:
        first = card->Make(DXGI_FORMAT_R16G16B16A16_FLOAT, 8, grid);
        second = card->Make(DXGI_FORMAT_R16_FLOAT, 2, grid);
        first_result = &first;
        break;
      case RrgPlaceKind::REFLECT:
        first = card->Make(DXGI_FORMAT_R16G16B16A16_FLOAT, 8, grid);
        second = card->Make(DXGI_FORMAT_R8_UNORM, 1, grid);
        written_first = card->Make(DXGI_FORMAT_R16G16B16A16_FLOAT, 8, grid);
        first_result = &written_first;
        second_result = &second;
        break;
      case RrgPlaceKind::TORCHES:
        first = card->Make(DXGI_FORMAT_R16G16B16A16_FLOAT, 8, grid);
        second = card->Make(DXGI_FORMAT_R16G16B16A16_FLOAT, 8, grid);
        first_result = &first;
        second_result = &second;
        break;
    }
    for (Texture* texture : {&normals, &roughness, &diffuse_albedo, &specular_albedo, &motion}) texture->state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  }

  void CameraAt(uint32_t frame) {
    last_camera = camera;
    last_jitter = jitter;
    const auto t = static_cast<float>(frame);
    const float away = (cell.cut_at != 0 && frame >= cell.cut_at ? 40.f : 0.f);
    const float turn = (cell.path == Path::TURN ? 0.007f * t : 0.f) + (away * 0.01f);
    Vec position = {away, 6.f, -20.f};
    if (cell.path == Path::PAN) position.x += 0.3f * t;
    if (cell.path == Path::WALK) position.z += 0.2f * t;
    camera.forward = Unit({std::sin(turn), -0.2f, std::cos(turn)});
    camera.right = Unit(Cross({0.f, 1.f, 0.f}, camera.forward));
    camera.up = Cross(camera.forward, camera.right);
    camera.position = position * (1.f / cell.metres_per_unit);
    camera.near_plane = 0.1f / cell.metres_per_unit;
    camera.y_scale = 1.5f;
    camera.x_scale = 1.5f * static_cast<float>(cell.render[1]) / static_cast<float>(cell.render[0]);
    // Halton 2, 3.
    const auto halton = [](uint32_t index, uint32_t base) {
      float result = 0.f;
      float part = 1.f;
      for (; index != 0; index /= base) result += (part /= static_cast<float>(base)) * static_cast<float>(index % base);
      return result;
    };
    jitter = {halton((frame % 8) + 1, 2) - 0.5f, halton((frame % 8) + 1, 3) - 0.5f};
  }

  // The picture's part of what the grid covers.
  [[nodiscard]] float GridShare(size_t axis) const { return static_cast<float>(cell.render[axis]) / static_cast<float>(grid[axis] * cell.scale); }

  // The registers a game with a jittered matrix sends.
  [[nodiscard]] std::array<float, 16> Sent(const Camera& of, const std::array<float, 2>& with) const {
    std::array<float, 16> rows = of.Rows();
    const std::array<float, 2> shift = {2.f * with[0] * cell.in_matrix / static_cast<float>(cell.render[0]), -2.f * with[1] * cell.in_matrix / static_cast<float>(cell.render[1])};
    for (size_t word = 0; word < 8; ++word) rows[word] += shift[word / 4] * rows[12 + (word % 4)];
    return rows;
  }

  void Draw(uint32_t frame) {
    const float unit = 1.f / cell.metres_per_unit;
    const float width = static_cast<float>(cell.render[0]);
    const float height = static_cast<float>(cell.render[1]);
    const Vec eye = camera.position * cell.metres_per_unit;
    const std::array<float, 16> before = last_camera.Rows();
    auto* position = positions.As<std::array<float, 4>>();
    auto* normal = normals.As<std::array<uint16_t, 4>>();
    auto* moved = motion.As<std::array<uint16_t, 4>>();
    for (uint32_t y = 0; y < cell.render[1]; ++y) {
      for (uint32_t x = 0; x < cell.render[0]; ++x) {
        const size_t index = (size_t{y} * cell.render[0]) + x;
        // The picture is drawn moved by `jitter` render pixels: this pixel shows what lies that much to the other side.
        const float ndc_x = (((static_cast<float>(x) + 0.5f - jitter[0]) / width) * 2.f) - 1.f;
        const float ndc_y = 1.f - (((static_cast<float>(y) + 0.5f - jitter[1]) / height) * 2.f);
        const Vec ray = (camera.right * (ndc_x / camera.x_scale)) + (camera.up * (ndc_y / camera.y_scale)) + camera.forward;
        float nearest = 1e9f;
        Vec facing;
        if (ray.y < 0.f) {
          nearest = -eye.y / ray.y;
          facing = {0.f, 1.f, 0.f};
        }
        if (const float wall = (60.f - eye.z) / ray.z; ray.z > 0.f && wall < nearest && eye.y + (ray.y * wall) < 9.f) {
          nearest = wall;
          facing = {0.f, 0.f, -1.f};
        }
        const Vec to_ball = eye - Vec{2.f, 3.f, 4.f};
        const float a = Dot(ray, ray);
        const float b = Dot(ray, to_ball);
        if (const float inside = (b * b) - (a * (Dot(to_ball, to_ball) - 9.f)); inside > 0.f) {
          if (const float ball = (-b - std::sqrt(inside)) / a; ball > 0.f && ball < nearest) {
            nearest = ball;
            facing = Unit(eye + (ray * ball) - Vec{2.f, 3.f, 4.f});
          }
        }
        if (nearest > 2000.f) {
          position[index] = {};
          normal[index] = {};
          moved[index] = {};
          continue;
        }
        const Vec at = (eye + (ray * nearest)) * unit;
        const Vec from = at - camera.position;
        position[index] = {at.x, at.y, at.z, std::sqrt(Dot(from, from))};
        normal[index] = {Half(facing.x), Half(facing.y), Half(facing.z), 0};
        const auto row = [&](size_t line) { return (at.x * before[line * 4]) + (at.y * before[(line * 4) + 1]) + (at.z * before[(line * 4) + 2]) + before[(line * 4) + 3]; };
        const float then_x = ((row(0) / row(3)) + 1.f) * 0.5f * width;
        const float then_y = (1.f - (row(1) / row(3))) * 0.5f * height;
        moved[index] = {Half(then_x - ((ndc_x + 1.f) * 0.5f * width)), Half(then_y - ((1.f - ndc_y) * 0.5f * height)), 0, 0};
      }
    }
    std::ranges::fill(roughness.data, uint8_t{128});
    std::ranges::fill(diffuse_albedo.data, uint8_t{100});
    std::ranges::fill(specular_albedo.data, uint8_t{12});
    auto* texels = sun.As<std::array<float, 4>>();
    texels[0] = {TOWARD_SUN.x, TOWARD_SUN.y, TOWARD_SUN.z, 1.f};
    texels[1] = {camera.position.x, camera.position.y, camera.position.z, 0.f};
    texels[2] = {SUN_LIGHT[0], SUN_LIGHT[1], SUN_LIGHT[2], 1.f};
    for (uint32_t y = 0; y < grid[1]; ++y) {
      for (uint32_t x = 0; x < grid[0]; ++x) {
        const size_t index = (size_t{y} * grid[0]) + x;
        const std::array<uint32_t, 2> pixel = {std::min((x * cell.scale) + (cell.scale / 2), cell.render[0] - 1), std::min((y * cell.scale) + (cell.scale / 2), cell.render[1] - 1)};
        const std::array<float, 4>& here = position[(size_t{pixel[1]} * cell.render[0]) + pixel[0]];
        const bool surface = here[3] > 0.f;
        const auto square = static_cast<int32_t>(std::floor(here[0] * cell.metres_per_unit / 4.f) + std::floor(here[2] * cell.metres_per_unit / 4.f) + std::floor(here[1] * cell.metres_per_unit / 4.f));
        const bool dark = (square & 1) != 0;
        const float noise = Noise(x, y, frame);
        const float light = (dark ? 0.2f : 2.f) * (0.5f + noise);
        const auto share = static_cast<uint8_t>(((dark ? 0.3f : 0.8f) + (0.2f * noise)) * 255.f);
        switch (cell.kind) {
          case RrgPlaceKind::TRACE:
            first.As<std::array<uint16_t, 2>>()[index] = (!surface                    ? std::array<uint16_t, 2>{Half(1.f), 0}
                                                          : noise < (dark ? 0.9f : 0.1f) ? std::array<uint16_t, 2>{0, Half((2.f + (5.f * noise)) * unit)}
                                                                                         : std::array<uint16_t, 2>{Half(1.f), 0});
            second.data[index] = (surface ? share : 255);
            written_first.data[index] = 0;
            break;
          case RrgPlaceKind::BOUNCE:
            first.As<std::array<uint16_t, 4>>()[index] = {Half(surface ? light : 0.f), Half(surface ? light * 0.5f : 0.f), Half(surface ? light * 0.25f : 0.f), Half(here[3])};
            second.As<uint16_t>()[index] = Half((noise < 0.3f ? 50.f : 5.f * noise) * unit);
            break;
          case RrgPlaceKind::REFLECT: {
            // Too rough for its own rays.
            const bool out = surface && (cell.few_smooth ? ((x / 40) % 4 != 0 || (y / 40) % 4 != 1) : (((x / 40) + (y / 40)) & 1) != 0);
            first.As<std::array<uint16_t, 4>>()[index] = {Half(surface && !out ? light : 0.f), Half(surface && !out ? light * 0.5f : 0.f), 0, Half(out ? -1.f : noise < 0.3f ? 65504.f : 30.f * noise * unit)};
            second.data[index] = share;
            written_first.As<std::array<uint16_t, 4>>()[index] = {0, 0, 0, Half(surface && !out ? 0.5f : 0.f)};
            break;
          }
          case RrgPlaceKind::TORCHES:
            first.As<std::array<uint16_t, 4>>()[index] = {Half(surface ? light : 0.f), 0, 0, Half(0.25f)};
            second.As<std::array<uint16_t, 4>>()[index] = {Half(surface ? light * 0.1f : 0.f), 0, 0, Half(0.75f)};
            break;
        }
      }
    }
  }

  std::vector<const Texture*> Uploads() const {
    std::vector<const Texture*> all = {&positions, &sun, &normals, &roughness, &diffuse_albedo, &specular_albedo, &motion, &first, &second};
    if (written_first.resource) all.push_back(&written_first);
    return all;
  }

  // The picture's own middle against the positions': the jitter the grid was drawn with, in clip units, whatever anybody says.
  // AMD's middle of a texel: (texel + 0.5) / grid (DenoisingPrepare.cs.hlsl:106), and the grid is all it knows of the picture.
  std::array<float, 2> MeasuredJitter() {
    const std::array<float, 16> rows = camera.Rows();
    const auto* position = positions.As<std::array<float, 4>>();
    std::vector<float> across;
    std::vector<float> down;
    for (uint32_t y = 0; y < grid[1]; y += 3) {
      for (uint32_t x = 0; x < grid[0]; x += 3) {
        const uint32_t px = std::min((x * cell.scale) + (cell.scale / 2), cell.render[0] - 1);
        const uint32_t py = std::min((y * cell.scale) + (cell.scale / 2), cell.render[1] - 1);
        const std::array<float, 4>& at = position[(size_t{py} * cell.render[0]) + px];
        if (at[3] <= 0.f) continue;
        const auto row = [&](size_t line) { return (at[0] * rows[line * 4]) + (at[1] * rows[(line * 4) + 1]) + (at[2] * rows[(line * 4) + 2]) + rows[(line * 4) + 3]; };
        across.push_back((((static_cast<float>(x) + 0.5f) / static_cast<float>(grid[0]) * 2.f) - 1.f) - (GridShare(0) * row(0) / row(3)));
        down.push_back((1.f - ((static_cast<float>(y) + 0.5f) / static_cast<float>(grid[1]) * 2.f)) - (GridShare(1) * row(1) / row(3)));
      }
    }
    const auto median = [](std::vector<float>* values) {
      std::nth_element(values->begin(), values->begin() + (values->size() / 2), values->end());
      return (*values)[values->size() / 2];
    };
    return {median(&across), median(&down)};
  }

  // What the game must read of the first and second result: AMD's picture (`amd`; the mock's is its input) or NRD's (0.5).
  struct Expected {
    std::vector<float> first;  // rgb's first two, a
    std::vector<float> second;
  };
  Expected Picture(bool amd, uint32_t origin) {
    Expected expected;
    const size_t count = size_t{grid[0]} * grid[1];
    const auto* position = positions.As<std::array<float, 4>>();
    for (size_t index = 0; index < count; ++index) {
      const uint32_t x = static_cast<uint32_t>(index % grid[0]);
      const uint32_t y = static_cast<uint32_t>(index / grid[0]);
      const uint32_t px = std::min((x * cell.scale) + (cell.scale / 2), cell.render[0] - 1);
      const uint32_t py = std::min((y * cell.scale) + (cell.scale / 2), cell.render[1] - 1);
      const bool surface = position[(size_t{py} * cell.render[0]) + px][3] > 0.f;
      const bool light = cell.kind != RrgPlaceKind::TRACE;
      std::array<float, 3> a = {0.5f, 0.5f, 0.5f};
      float b = 0.5f;
      if (amd && light) {
        const std::array<uint16_t, 4>& in = first.As<std::array<uint16_t, 4>>()[index];
        a = {FromHalf(in[0]), FromHalf(in[1]), FromHalf(in[3])};
        if (cell.kind == RrgPlaceKind::REFLECT) {
          const float share = FromHalf(written_first.As<std::array<uint16_t, 4>>()[index][3]);
          const bool out = surface && a[2] < 0.f;
          const bool lit = share > 0.f && !out && (cell.signals & RRG_SIGNAL_INDIRECT_SPECULAR) != 0;
          a = {(lit ? a[0] / share : 0.f), (lit ? a[1] / share : 0.f), share};
          b = ((out || (cell.signals & RRG_SIGNAL_INDIRECT_SPECULAR) == 0) && surface ? static_cast<float>(second.data[index]) / 255.f : 1.f);
        } else if (cell.kind == RrgPlaceKind::TORCHES) {
          b = FromHalf(second.As<std::array<uint16_t, 4>>()[index][0]);
        }
      } else if (amd) {
        a[0] = ((cell.signals & RRG_SIGNAL_DOMINANT_LIGHT) == 0 ? 0.f : !surface ? 1.f : FromHalf(first.As<std::array<uint16_t, 2>>()[index][0]));
        // A checkerboard: the pair's traced pixel, (x ^ y) & 1 == origin.
        const size_t traced = (cell.checkerboard == 0 ? index : ((index & ~size_t{1}) + ((y ^ origin) & 1u)));
        b = (!surface ? 1.f : static_cast<float>(second.data[traced]) / 255.f);
      }
      expected.first.insert(expected.first.end(), a.begin(), (light ? a.end() : a.begin() + 1));
      if (second_result != nullptr) expected.second.push_back(b);
    }
    return expected;
  }
};

// Its texels against `expected` (`words`: how many of the texel's an entry holds).
size_t Wrong(const Texture& texture, const uint8_t* mapped, const std::vector<float>& expected, size_t words) {
  const uint32_t pitch = Card::Footprint(texture, 0).Footprint.RowPitch;
  size_t wrong = 0;
  for (uint32_t y = 0; y < texture.size[1]; ++y) {
    for (uint32_t x = 0; x < texture.size[0]; ++x) {
      const uint8_t* at = mapped + (size_t{y} * pitch) + (size_t{x} * texture.texel);
      const float* want = &expected[((size_t{y} * texture.size[0]) + x) * words];
      bool good = true;
      for (size_t word = 0; word < words; ++word) {
        float is = static_cast<float>(*at) / 255.f;
        if (texture.texel == 8) is = FromHalf(reinterpret_cast<const uint16_t*>(at)[word == 2 ? 3 : word]);
        good = good && std::abs(is - want[word]) <= std::max(0.0045f, 0.002f * std::abs(want[word]));  // a step of 8 bits, two of a half
      }
      wrong += (good ? 0 : 1);
    }
  }
  return wrong;
}

struct Ran {
  Faults faults;
  uint32_t shown = 0;
  uint32_t made_at = 0;       // the frame its context was there
  uint32_t first_shown = 0;   // the frame, from 1 (0: never)
  uint32_t last_shown = 0;
  uint32_t dispatched = 0;
  std::vector<std::string> lines;
  double slowest_ms = 0.;     // Begin, Record and End together
  double usual_ms = 0.;       // the median
  bool stopped = false;       // a fault that must not reach the card
};

// A helper's trace, bounce or reflections over the cell's frames.
class Helper {
 public:
  Card* card;
  std::unique_ptr<RrgSets> own_sets = std::make_unique<RrgSets>();
  RrgLibrary* library;
  RrgSets* sets = own_sets.get();
  Stage stage;
  std::unique_ptr<RrgContext> context = std::make_unique<RrgContext>();
  std::array<std::array<ComPtr<ID3D12Resource>, 2>, Card::SLOTS> readback;
  std::array<std::array<const uint8_t*, 2>, Card::SLOTS> mapped = {};
  std::array<Stage::Expected, Card::SLOTS> expected;
  std::array<uint32_t, Card::SLOTS> expected_frame = {};
  std::array<bool, Card::SLOTS> expects = {};
  std::array<bool, Card::SLOTS> expects_amd = {};
  ComPtr<ID3D12DescriptorHeap> shown_heap;
  ComPtr<ID3D12DescriptorHeap> hidden_heap;
  uint32_t frame = 0;
  uint32_t last_dispatch = 0;
  bool any_dispatch = false;
  Ran ran;
  bool held = false;  // the frame is recorded and never handed to the card
  bool skip = false;  // the request ends between Begin and Record
  std::vector<double> times;
  std::function<void(ID3D12GraphicsCommandList*)> after_record;
  std::function<void(uint32_t, RrgAsk*, RrgRequest*)> lie;  // the request as a faulty caller would send it (the request is null in Begin's turn)

  Helper(Card* with, RrgLibrary* of, const Cell& cell, RrgSets* shared = nullptr) : card(with), library(of) {
    if (shared != nullptr) sets = shared;
    std::string error;
    if (!context->Create(library, sets, card->device, cell.kind, passes.Of(cell.kind), &error)) Line(false, cell.name + ": " + error);
    const D3D12_DESCRIPTOR_HEAP_DESC desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 2, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    const D3D12_DESCRIPTOR_HEAP_DESC hidden = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 2};
    card->device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(shown_heap.GetAddressOf()));
    card->device->CreateDescriptorHeap(&hidden, IID_PPV_ARGS(hidden_heap.GetAddressOf()));
    SetCell(cell);
  }

  void SetCell(const Cell& cell) {
    Drain();
    stage = {};
    stage.Create(card, cell);
    UINT part = 0;
    for (const Texture* texture : {stage.first_result, stage.second_result}) {
      const UINT at = part++;
      for (UINT slot = 0; slot < Card::SLOTS; ++slot) {
        readback[slot][at].Reset();
        if (texture == nullptr) continue;
        readback[slot][at] = card->Buffer(D3D12_HEAP_TYPE_READBACK, uint64_t{Card::Footprint(*texture, 0).Footprint.RowPitch} * texture->size[1]);
        readback[slot][at]->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&mapped[slot][at])));
      }
      if (texture == nullptr) continue;
      const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = texture->format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
      const UINT64 step = UINT64{at} * card->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      card->device->CreateUnorderedAccessView(texture->resource.Get(), nullptr, &view, {shown_heap->GetCPUDescriptorHandleForHeapStart().ptr + step});
      card->device->CreateUnorderedAccessView(texture->resource.Get(), nullptr, &view, {hidden_heap->GetCPUDescriptorHandleForHeapStart().ptr + step});
    }
    stage.CameraAt(frame);
  }

  void Fault(const std::string& name) { ++ran.faults[name]; }

  void Judge(UINT slot) {
    if (!std::exchange(expects[slot], false)) return;
    const char* who = (expects_amd[slot] ? "AMD's" : "NRD's");
    const size_t first = Wrong(*stage.first_result, mapped[slot][0], expected[slot].first, (stage.cell.kind == RrgPlaceKind::TRACE ? 1 : 3));
    if (first != 0) Fault(std::format("{} first picture is wrong", who));
    if (stage.second_result != nullptr && Wrong(*stage.second_result, mapped[slot][1], expected[slot].second, 1) != 0) Fault(std::format("{} second picture is wrong", who));
  }
  void Drain() {
    card->Wait(card->value);
    for (UINT slot = 0; slot < Card::SLOTS; ++slot) Judge(slot);
  }

  // The dispatch's words against this frame.
  void Compare(const RrgDecision& decision, bool must_reset) {
    const MockDispatch& said = mock.state->last;
    const Cell& cell = stage.cell;
    const auto near_to = [](float is, float want, float within) { return std::abs(is - want) <= within; };
    if (said.size != stage.grid) Fault("size");
    if (said.signals != cell.signals) Fault("signals");
    if (said.motion_scale != std::array<float, 3>{1.f, 1.f, 1.f}) Fault("motion scale");
    if (said.bounds != std::array<float, 2>{0.f, 60000.f}) Fault("depth bounds");
    const bool reset = (said.flags & FFX_DENOISER_DISPATCH_RESET) != 0;
    if (reset && !must_reset) Fault("reset without a reason");
    if (!reset && must_reset) Fault("no reset");
    if ((said.flags & ~static_cast<uint32_t>(FFX_DENOISER_DISPATCH_RESET)) != 0) Fault("another flag");
    // Jitter: 0.02 render pixels.
    const std::array<float, 2> measured = stage.MeasuredJitter();
    std::array<float, 2> want = measured;
    float within = 0.04f / static_cast<float>(cell.render[0]);
    if (cell.jitter_mode == RrgJitter::PIXELS) {  // the same shift in the grid's texels, y down
      want = {measured[0] * 0.5f * static_cast<float>(stage.grid[0]), measured[1] * -0.5f * static_cast<float>(stage.grid[1])};
      within = 0.02f;
    } else if (cell.jitter_mode == RrgJitter::NONE) {
      want = {};
    }
    if (!near_to(said.jitter[0], want[0], within) || !near_to(said.jitter[1], want[1], within)) Fault("jitter");
    // A point through the view and the projection, as AMD multiplies: row vectors, metres.
    const Camera& camera = stage.camera;
    const float metres = cell.metres_per_unit;
    const Vec eye = camera.position * metres;
    const auto times_matrix = [](const std::array<float, 4>& v, const std::array<float, 16>& m) {
      std::array<float, 4> out = {};
      for (size_t column = 0; column < 4; ++column) {
        for (size_t line = 0; line < 4; ++line) out[column] += v[line] * m[(line * 4) + column];
      }
      return out;
    };
    const float ahead = (cell.view_down_z ? -1.f : 1.f);  // the view's z of what lies before the camera
    for (const Vec& offset : {Vec{0.f, 0.f, 10.f}, Vec{3.f, -2.f, 25.f}, Vec{-40.f, 9.f, 60.f}}) {
      const Vec point = eye + (camera.right * offset.x) + (camera.up * offset.y) + (camera.forward * offset.z);
      const std::array<float, 4> seen = times_matrix({point.x, point.y, point.z, 1.f}, said.view);
      if (!near_to(seen[0], offset.x, 0.01f) || !near_to(seen[1], offset.y, 0.01f) || !near_to(seen[2], ahead * offset.z, 0.01f) || !near_to(seen[3], 1.f, 1e-5f)) Fault("view");
      const std::array<float, 4> clip = times_matrix({offset.x, offset.y, ahead * offset.z, 1.f}, said.projection);
      if (!near_to(clip[0], offset.x * camera.x_scale * stage.GridShare(0), 0.01f) || !near_to(clip[1], offset.y * camera.y_scale * stage.GridShare(1), 0.01f) || !near_to(clip[2], camera.near_plane * metres, 1e-4f) || !near_to(clip[3], offset.z, 1e-4f)) {
        Fault("projection");
      }
    }
    if (!near_to(said.determinant, ahead * Dot(Cross(camera.right, camera.up), camera.forward), 1e-3f)) Fault("view's side");
    // Each texel back to the world as AMD's code does it: its middle by the grid, less the jitter, the depth, the two matrices.
    // Against the pixel the rays started from; nothing here knows the picture's size or the scale. Texels past the picture's edge
    // hold the edge's pixel.
    if (cell.jitter_mode != RrgJitter::NONE) {
      // Clip units, y up, whichever way they were sent.
      const std::array<float, 2> clip_jitter = {(cell.jitter_mode == RrgJitter::PIXELS) ? (said.jitter[0] * 2.f / static_cast<float>(said.size[0])) : said.jitter[0],
                                                (cell.jitter_mode == RrgJitter::PIXELS) ? (said.jitter[1] * -2.f / static_cast<float>(said.size[1])) : said.jitter[1]};
      const auto* position = stage.positions.As<std::array<float, 4>>();
      float farthest = 0.f;
      for (uint32_t y = 0; y < said.size[1]; y += 3) {
        for (uint32_t x = 0; x < said.size[0]; x += 3) {
          const uint32_t px = (x * cell.scale) + (cell.scale / 2);
          const uint32_t py = (y * cell.scale) + (cell.scale / 2);
          if (px >= cell.render[0] || py >= cell.render[1]) continue;
          const std::array<float, 4>& at = position[(size_t{py} * cell.render[0]) + px];
          if (at[3] <= 0.f) continue;
          const Vec truth = Vec{at[0], at[1], at[2]} * metres;
          const float z = ahead * Dot(truth - eye, camera.forward);
          const float w = z * said.projection[11];
          const std::array<float, 3> seen = {((((static_cast<float>(x) + 0.5f) / static_cast<float>(said.size[0]) * 2.f) - 1.f - clip_jitter[0]) * w) / said.projection[0],
                                             ((1.f - ((static_cast<float>(y) + 0.5f) / static_cast<float>(said.size[1]) * 2.f) - clip_jitter[1]) * w) / said.projection[5], z};
          std::array<float, 3> world = {};
          for (size_t line = 0; line < 3; ++line) {
            for (size_t column = 0; column < 3; ++column) world[line] += (seen[column] - said.view[12 + column]) * said.view[(line * 4) + column];
          }
          const Vec off = Vec{world[0], world[1], world[2]} - truth;
          farthest = std::max(farthest, std::sqrt(Dot(off, off)) / (at[3] * metres));
        }
      }
      if (farthest > 3e-4f) Fault("AMD's position");
    }
    const Vec moved = (reset ? Vec{} : (stage.last_camera.position - camera.position) * metres);
    if (!near_to(said.camera_delta[0], moved.x, 0.002f) || !near_to(said.camera_delta[1], moved.y, 0.002f) || !near_to(said.camera_delta[2], moved.z, 0.002f)) Fault("camera delta");
    if (said.sun) {
      if (Dot({said.sun_direction[0], said.sun_direction[1], said.sun_direction[2]}, TOWARD_SUN) > -0.99999f) Fault("sun direction");
      if (said.sun_emission != SUN_LIGHT) Fault("sun emission");
      if (!near_to(said.sun_radius, SUN_HALF_ANGLE, 1e-5f)) Fault("sun radius");
    }
    // The recorded order.
    std::vector<std::string> order = {"pack", "clear", "uav", "dispatch", "uav"};
    if (decision.check) order.insert(order.end(), {"check", "uav"});
    if (decision.show) order.insert(order.end(), {"finish", "uav"});
    std::vector<std::string> told = recorded;
    if (!dropped.empty()) {
      const auto last = std::find(told.rbegin(), told.rend(), dropped);
      if (last != told.rend()) told.erase(std::next(last).base());
    }
    if (told != order) Fault("order of the passes");
  }

  // One frame; false: the run is over (a fault that must not reach the card, or a list that did not close).
  bool Step(bool asked = true) {
    ++frame;
    const Cell& cell = stage.cell;
    const uint32_t local = frame;
    stage.CameraAt(local);
    stage.Draw(local);
    const UINT index = frame % Card::SLOTS;
    Card::Slot* slot = card->Open(index);
    Judge(index);
    // The stage's own positions stay in the world: everything AMD is told is judged by them.
    const std::vector<uint8_t> in_world = stage.positions.data;
    if (cell.from_eye) {
      const std::array<float, 3> eye = {stage.camera.position.x, stage.camera.position.y, stage.camera.position.z};
      auto* place = stage.positions.As<std::array<float, 4>>();
      for (size_t pixel = 0; pixel < size_t{cell.render[0]} * cell.render[1]; ++pixel) {
        for (size_t axis = 0; place[pixel][3] > 0.f && axis < 3; ++axis) place[pixel][axis] -= eye[axis];
      }
      stage.sun.As<std::array<float, 4>>()[1] = {};
    }
    for (const Texture* texture : stage.Uploads()) card->Upload(slot, *texture);
    stage.positions.data = in_world;
    const std::array<float, 16> now = stage.Sent(stage.camera, stage.jitter);
    const std::array<float, 16> before = stage.Sent(stage.last_camera, stage.last_jitter);
    const bool cut = cell.cut_at != 0 && local == cell.cut_at;
    RrgAsk ask = {.frame = frame, .asked = asked, .row_moved = !asked, .cut = cut, .size = stage.grid, .signals = cell.signals, .checkerboard = cell.checkerboard, .view_projection = now.data(), .previous_view_projection = before.data(), .metres_per_unit = cell.metres_per_unit};
    if (cell.from_eye) ask.eye = {stage.camera.position.x, stage.camera.position.y, stage.camera.position.z, 1.f};
    if (lie) lie(frame, &ask, nullptr);
    const auto started = std::chrono::steady_clock::now();
    RrgDecision decision = context->Begin(ask);
    bool amd = decision.show;
    const uint32_t origin = context->CheckerboardOrigin();
    const uint64_t at = card->value + 1;
    if (decision.dispatch && skip) {
      amd = false;
      any_dispatch = false;
    } else if (decision.dispatch) {
      RrgRequest request = {
          .list = slot->list.Get(),
          .slot = index,
          .fence = card->fence,
          .value = at,
          .render_size = cell.render,
          .scale = cell.scale,
          .first_range = 50.f / cell.metres_per_unit,
          .jitter = {stage.jitter[0] * (1.f - cell.in_matrix), stage.jitter[1] * (1.f - cell.in_matrix)},
          .jitter_mode = cell.jitter_mode,
          .view_down_z = cell.view_down_z,
          .toward_sun = {TOWARD_SUN.x, TOWARD_SUN.y, TOWARD_SUN.z},
          .sun_light = SUN_LIGHT,
          .sun_cone = std::tan(SUN_HALF_ANGLE),
          .flags = RRG_GUIDES | (cell.game_motion ? RRG_GAME_MOTION : 0u),
          .positions = stage.positions.View(),
          .sun = stage.sun.View(),
          .inputs = {stage.normals.View(), stage.roughness.View(), stage.diffuse_albedo.View(), stage.specular_albedo.View(), stage.motion.View(), stage.first.View(), stage.second.View()},
      };
      const std::array<uint32_t, 2> parts = RrgSignals(cell.signals);
      if (parts[0] != 0) request.written[0] = stage.first_result->View();
      if (parts[1] != 0) request.written[1] = stage.second_result->View();
      if (lie) lie(frame, nullptr, &request);
      recorded.clear();
      mock.state->fence = card->fence.Get();
      mock.state->value = at;
      mock.state->held = held;
      const uint32_t calls = mock.state->dispatches;
      const bool good = context->Record(request);
      if (mock.state->stop) {
        ran.stopped = true;
        slot->list->Close();  // never run; what waits for it goes on
        card->value = at;
        card->queue->Signal(card->fence.Get(), at);
        return false;
      }
      if (good) {
        ++ran.dispatched;
        const bool must_reset = !any_dispatch || last_dispatch + 1 != frame || cut;
        Compare(decision, must_reset);
        any_dispatch = true;
        last_dispatch = frame;
        if (after_record) after_record(slot->list.Get());
      } else {
        if (mock.state->dispatches != calls && std::ranges::find(recorded, "finish") != recorded.end()) Fault("a refused frame was finished");
        amd = false;
        any_dispatch = false;
      }
    } else {
      any_dispatch = false;
    }
    if (held) {
      slot->list->Close();
      return true;
    }
    context->End();
    times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
    if (!amd) {
      // NRD draws: 0.5 everywhere.
      ID3D12DescriptorHeap* heaps[] = {shown_heap.Get()};
      slot->list->SetDescriptorHeaps(1, heaps);
      const UINT64 step = card->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      UINT64 part = 0;
      const std::array<float, 4> half = {0.5f, 0.5f, 0.5f, 0.5f};
      for (const Texture* texture : {stage.first_result, stage.second_result}) {
        if (texture != nullptr) {
          slot->list->ClearUnorderedAccessViewFloat({shown_heap->GetGPUDescriptorHandleForHeapStart().ptr + (part * step)}, {hidden_heap->GetCPUDescriptorHandleForHeapStart().ptr + (part * step)},
                                                    texture->resource.Get(), half.data(), 0, nullptr);
        }
        ++part;
      }
    }
    UINT part = 0;
    for (const Texture* texture : {stage.first_result, stage.second_result}) {
      if (texture != nullptr) card->ReadBack(slot->list.Get(), *texture, readback[index][part].Get());
      ++part;
    }
    expected[index] = stage.Picture(amd, origin);
    expects[index] = true;
    expects_amd[index] = amd;
    if (amd) {
      ++ran.shown;
      ran.last_shown = frame;
      if (ran.first_shown == 0) ran.first_shown = frame;
    }
    if (!card->Submit(slot, at)) {
      expects[index] = false;
      Fault("the list did not close");
      return false;
    }
    TakeLines();
    return true;
  }
  void TakeLines() {
    for (std::string& line : library->TakeReport()) ran.lines.push_back(std::move(line));
  }
  // Until AMD's context answers (made or refused).
  void WaitMade() {
    for (int tries = 0; tries < 400 && library->CanRun() && (context->State() == RrgState::OFF || context->State() == RrgState::MAKING); ++tries) {
      if (!Step()) return;
      std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
  }
  void Close() {
    Drain();
    context->Release();
    for (int tries = 0; tries < 400 && mock.state->destroyed < mock.state->made; ++tries) std::this_thread::sleep_for(std::chrono::milliseconds{5});
    TakeLines();
    if (mock.state->destroyed != mock.state->made) Fault(std::format("{} contexts of {} destroyed", mock.state->destroyed, mock.state->made));
    for (const MockFault& fault : mock.state->faults) {
      if (fault.count != 0) ran.faults[fault.text.data()] += fault.count;
    }
    if (card->told) {
      for (UINT64 index = 0; index < card->told->GetNumStoredMessages(); ++index) {
        SIZE_T bytes = 0;
        card->told->GetMessage(index, nullptr, &bytes);
        std::vector<uint8_t> data(bytes);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(data.data());
        card->told->GetMessage(index, message, &bytes);
        if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) Fault(std::string("the debug layer: ") + std::string(message->pDescription).substr(0, 220));
      }
      card->told->ClearStoredMessages();
    }
    if (!times.empty()) {
      ran.slowest_ms = *std::ranges::max_element(times);
      std::ranges::nth_element(times, times.begin() + (times.size() / 2));
      ran.usual_ms = times[times.size() / 2];
    }
  }
};

int libraries = 0;
volatile LONG word = 0;
RrgLibrary* NewLibrary(Card* card, const std::filesystem::path& dlls, std::filesystem::path marker = {}, uint64_t session = 1, bool details = false) {
  if (marker.empty()) {
    marker = folder / std::format(L"cell_{}.mark", ++libraries);
    std::error_code ignored;
    std::filesystem::remove(marker, ignored);
  }
  auto* library = new RrgLibrary({.folder = dlls, .marker = marker, .helper_version = 1, .session = session, .details = details}, &word);  // never deleted, as in the helper
  library->Ask(card->device, card->adapter.Get());
  for (int tries = 0; tries < 2000 && !library->CanRun() && library->Reason().empty(); ++tries) std::this_thread::sleep_for(std::chrono::milliseconds{2});
  return library;
}

bool In(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool Has(const std::vector<std::string>& lines, const std::string& text) {
  return std::ranges::any_of(lines, [&](const std::string& line) { return In(line, text); });
}
size_t Count(const std::vector<std::string>& lines, const std::string& text) {
  return static_cast<size_t>(std::ranges::count_if(lines, [&](const std::string& line) { return In(line, text); }));
}

Ran Run(Card* card, const Cell& cell, const MockPlan& plan = {}, const std::function<void(uint32_t, RrgAsk*, RrgRequest*)>& lie = {}) {
  mock.Start(plan);
  Helper helper(card, NewLibrary(card, folder), cell);
  helper.lie = lie;
  bool runs = helper.Step();
  if (runs) helper.WaitMade();
  helper.ran.made_at = helper.frame;
  helper.stage.cell.cut_at += (cell.cut_at != 0 ? helper.frame : 0);
  for (uint32_t index = 0; index < cell.frames && !helper.ran.stopped && helper.Step(); ++index) {
  }
  helper.Close();
  return helper.ran;
}


constexpr uint32_t REFLECTIONS = RRG_SIGNAL_INDIRECT_SPECULAR | RRG_SIGNAL_SPECULAR_OCCLUSION;
constexpr uint32_t TORCHES = RRG_SIGNAL_DIRECT_DIFFUSE | RRG_SIGNAL_DIRECT_SPECULAR;

// T2, T2b: every word and both pictures.
void WordCells(Card* card) {
  const std::vector<Cell> cells = {
      {.name = "sun and ambient, a turn with a cut", .render = {640, 360}, .frames = 300, .cut_at = 170, .path = Path::TURN},
      {.name = "sun and ambient, a pan, the game's motion", .render = {480, 270}, .frames = 80, .path = Path::PAN, .game_motion = true},
      {.name = "sun alone, a walk", .signals = RRG_SIGNAL_DOMINANT_LIGHT, .frames = 80, .path = Path::WALK},
      {.name = "ambient alone", .signals = RRG_SIGNAL_AMBIENT_OCCLUSION, .frames = 80},
      {.name = "ambient as a checkerboard, a turn with a cut", .checkerboard = RRG_SIGNAL_AMBIENT_OCCLUSION, .frames = 80, .cut_at = 41, .path = Path::TURN},
      {.name = "ambient alone as a checkerboard", .signals = RRG_SIGNAL_AMBIENT_OCCLUSION, .checkerboard = RRG_SIGNAL_AMBIENT_OCCLUSION, .frames = 80},
      {.name = "campaign map, 25 m a unit, a walk", .metres_per_unit = 25.f, .frames = 80, .path = Path::WALK},
      {.name = "jitter as the sample sends it", .frames = 40, .jitter_mode = RrgJitter::SAMPLE},
      {.name = "no jitter sent", .frames = 40, .jitter_mode = RrgJitter::NONE},
      {.name = "a still camera", .frames = 40, .path = Path::STILL},
      {.name = "the jitter in the matrix, a still camera", .frames = 80, .path = Path::STILL, .in_matrix = 1.f},
      {.name = "the jitter in the matrix, a turn with a cut", .frames = 80, .cut_at = 40, .path = Path::TURN, .in_matrix = 1.f},
      {.name = "half of it in the matrix, bounce at 1/2, 25 m a unit", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .scale = 2, .metres_per_unit = 25.f, .frames = 80, .path = Path::WALK, .in_matrix = 0.5f},
      {.name = "the jitter in the matrix, sent as the sample does", .frames = 40, .jitter_mode = RrgJitter::SAMPLE, .in_matrix = 1.f},
      {.name = "bounce at 1/1", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .frames = 80},
      {.name = "bounce at 1/2, a walk", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .scale = 2, .frames = 80, .path = Path::WALK},
      {.name = "bounce at 1/4", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .scale = 4, .frames = 80},
      {.name = "bounce at 1/2, jitter as the sample sends it", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .scale = 2, .frames = 40, .jitter_mode = RrgJitter::SAMPLE},
      {.name = "reflections and occlusion", .kind = RrgPlaceKind::REFLECT, .signals = REFLECTIONS, .render = {640, 360}, .frames = 80},
      {.name = "specular occlusion alone", .kind = RrgPlaceKind::REFLECT, .signals = RRG_SIGNAL_SPECULAR_OCCLUSION, .frames = 80},
      {.name = "torches", .kind = RrgPlaceKind::TORCHES, .signals = TORCHES, .frames = 80},
      {.name = "bounce at 1/4 of 1477 x 831", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {1477, 831}, .scale = 4, .frames = 20, .path = Path::WALK},
      {.name = "bounce at 1/4 of 1477 x 831, the jitter in the matrix, a view along -z", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {1477, 831}, .scale = 4, .frames = 20, .in_matrix = 1.f, .view_down_z = true},
      {.name = "bounce at 1/2 of 853 x 481, jitter as the sample sends it", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {853, 481}, .scale = 2, .frames = 20, .jitter_mode = RrgJitter::SAMPLE},
      {.name = "a view along -z, a turn with a cut", .frames = 80, .cut_at = 40, .path = Path::TURN, .view_down_z = true},
      {.name = "a view along -z, bounce at 1/2, 25 m a unit", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .scale = 2, .metres_per_unit = 25.f, .frames = 40, .path = Path::WALK, .view_down_z = true},
      {.name = "a view along -z, reflections and occlusion", .kind = RrgPlaceKind::REFLECT, .signals = REFLECTIONS, .render = {640, 360}, .frames = 40, .view_down_z = true},
      {.name = "a view along -z, torches", .kind = RrgPlaceKind::TORCHES, .signals = TORCHES, .frames = 40, .view_down_z = true},
  };
  for (const Cell& cell : cells) {
    const Ran ran = Run(card, cell, {.still = (cell.path == Path::STILL ? 1 : 0)});
    Line(ran.faults.empty() && ran.first_shown != 0 && ran.first_shown < ran.made_at + 40 && Has(ran.lines, std::format("; jitter {}: ", static_cast<uint32_t>(cell.jitter_mode)))
             && Has(ran.lines, (cell.view_down_z ? "looks along -z, determinant -1)" : "looks along +z, determinant 1)")),
         std::format("{}: {}; AMD's from frame {}, {} of {} frames; {:.2f} ms a frame", cell.name, Told(ran.faults), ran.first_shown - ran.made_at, ran.shown, cell.frames, ran.usual_ms));
    if (ran.first_shown == 0) {
      for (const std::string& line : ran.lines) std::printf("  %s\n", line.c_str());
    }
  }
  // The depth and the motion AMD reads, read back, against the stage's cameras: positions from the map's origin and from the eye.
  // Bars: depth 1 / 10000, motion 0.02 pixels and 2 mm.
  for (Cell cell : {Cell{.name = "a walk", .path = Path::WALK}, Cell{.name = "a pan, 25 m a unit, the jitter in the matrix", .metres_per_unit = 25.f, .path = Path::PAN, .in_matrix = 1.f},
                    Cell{.name = "a turn, bounce at 1/2", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .scale = 2}}) {
    for (const bool from_eye : {false, true}) {
      cell.from_eye = from_eye;
      mock.Start({});
      Helper helper(card, NewLibrary(card, folder), cell);
      helper.WaitMade();
      std::array<Texture, 2> sent;
      planted = [&](ffxDispatchDescHeader* head) {
        const auto* desc = reinterpret_cast<const ffxDispatchDescDenoiser*>(head);
        size_t part = 0;
        for (const FfxApiResource& resource : {desc->linearDepth, desc->motionVectors}) {
          auto* texture = static_cast<ID3D12Resource*>(resource.resource);
          sent[part++] = {.resource = texture, .format = texture->GetDesc().Format, .size = helper.stage.grid, .texel = (texture->GetDesc().Format == DXGI_FORMAT_R32_FLOAT ? 4u : 8u),
                          .state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
        }
      };
      std::array<ComPtr<ID3D12Resource>, 2> back;
      std::array<const uint8_t*, 2> bytes = {};
      for (size_t part = 0; part < back.size(); ++part) {
        back[part] = card->Buffer(D3D12_HEAP_TYPE_READBACK, Card::SPACE);
        back[part]->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&bytes[part])));
      }
      bool copied = false;
      helper.after_record = [&](ID3D12GraphicsCommandList* list) {
        for (size_t part = 0; part < back.size(); ++part) card->ReadBack(list, sent[part], back[part].Get());
        copied = true;
      };
      float depth_off = 0.f;
      std::array<float, 2> motion_off = {};  // pixels, metres
      uint32_t frames = 0;
      uint64_t texels = 0;
      for (uint32_t step = 0; step < 24; ++step) {
        copied = false;
        helper.Step();
        if (!copied) continue;
        card->Wait(card->value);
        ++frames;
        const Stage& stage = helper.stage;
        const std::array<float, 16> now = stage.camera.Rows();
        const std::array<float, 16> before = stage.last_camera.Rows();
        for (uint32_t y = 0; y < stage.grid[1]; ++y) {
          for (uint32_t x = 0; x < stage.grid[0]; ++x) {
            const size_t pixel = (size_t{(y * cell.scale) + (cell.scale / 2)} * cell.render[0]) + (x * cell.scale) + (cell.scale / 2);
            const std::array<float, 4>& at = reinterpret_cast<const std::array<float, 4>*>(stage.positions.data.data())[pixel];
            if (at[3] <= 0.f) continue;
            ++texels;
            const auto row = [&](const std::array<float, 16>& rows, size_t line) { return (at[0] * rows[line * 4]) + (at[1] * rows[(line * 4) + 1]) + (at[2] * rows[(line * 4) + 2]) + rows[(line * 4) + 3]; };
            const auto texel = [&](size_t part) { return bytes[part] + (size_t{y} * Card::Footprint(sent[part], 0).Footprint.RowPitch) + (size_t{x} * sent[part].texel); };
            float depth = 0.f;
            std::memcpy(&depth, texel(0), sizeof(depth));
            std::array<uint16_t, 4> motion = {};
            std::memcpy(motion.data(), texel(1), sizeof(motion));
            const float z = row(now, 3);
            const float z_before = row(before, 3);
            depth_off = std::max(depth_off, std::abs((depth / (z * cell.metres_per_unit)) - 1.f));
            const float right = ((row(before, 0) / z_before) - (row(now, 0) / z)) * 0.5f;
            const float down = ((row(before, 1) / z_before) - (row(now, 1) / z)) * -0.5f;
            motion_off[0] = std::max({motion_off[0], std::abs(FromHalf(motion[0]) - right) * static_cast<float>(cell.render[0]), std::abs(FromHalf(motion[1]) - down) * static_cast<float>(cell.render[1])});
            motion_off[1] = std::max(motion_off[1], std::abs(FromHalf(motion[2]) - ((z_before - z) * cell.metres_per_unit)));
          }
        }
      }
      planted = {};
      helper.after_record = {};
      helper.Close();
      Line(helper.ran.faults.empty() && frames > 8 && texels > 100000 && depth_off < 1e-4f && motion_off[0] < 0.02f && motion_off[1] < 0.002f,
           std::format("AMD's depth and motion, {}, places from {}: {} frames, {} texels, depth {:.1e} off, motion {:.4f} pixels and {:.4f} m ({})", cell.name, (from_eye ? "the eye" : "the map's origin"), frames,
                       texels, depth_off, motion_off[0], motion_off[1], Told(helper.ran.faults)));
    }
  }
}

// Each of these must be named by the check it is for.
void PlantedCells(Card* card) {
  const auto find = [](ffxDispatchDescHeader* head, uint64_t type) {
    ffxApiHeader* at = head;
    while (at != nullptr && at->type != type) at = at->pNext;
    return at;
  };
  const auto main_desc = [](ffxDispatchDescHeader* head) { return reinterpret_cast<ffxDispatchDescDenoiser*>(head); };
  const auto sun_desc = [&](ffxDispatchDescHeader* head) { return reinterpret_cast<ffxDispatchDescDenoiserDominantLight*>(find(head, FFX_API_DISPATCH_DESC_TYPE_DENOISER_DOMINANT_LIGHT)); };
  const Cell trace = {.name = "trace", .frames = 14, .cut_at = 9, .path = Path::WALK};
  Cell campaign = trace;
  campaign.metres_per_unit = 25.f;
  const Cell half_size = {.name = "bounce", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .scale = 2, .frames = 14, .path = Path::WALK};
  struct Planted {
    std::string name;
    std::string caught_by;
    Cell cell;
    std::function<void(ffxDispatchDescHeader*)> change;
    bool stops = false;
  };
  static ffxDispatchDescDenoiserAmbientOcclusion again;
  static ffxApiHeader stranger;
  static ComPtr<ID3D12Resource> wrong_format;
  static ComPtr<ID3D12Resource> wrong_size;
  static float last_jitter[2];
  RrgTexture made;
  RrgMakeTexture(card->device.Get(), trace.render, DXGI_FORMAT_R16_FLOAT, &made);
  wrong_format = made.resource;
  RrgMakeTexture(card->device.Get(), {trace.render[0] / 2, trace.render[1]}, DXGI_FORMAT_R32_FLOAT, &made);
  wrong_size = made.resource;
  const std::vector<Planted> all = {
      {"the sun's direction turned", "sun direction", trace, [=](auto* head) { sun_desc(head)->direction.x *= -1.f; sun_desc(head)->direction.y *= -1.f; sun_desc(head)->direction.z *= -1.f; }},
      {"the full angle as the radius", "sun radius", trace, [=](auto* head) { sun_desc(head)->angularRadius *= 2.f; }},
      {"the tangent of degrees", "sun radius", trace, [=](auto* head) { sun_desc(head)->angularRadius *= 57.2958f; }},
      {"no sun light", "sun emission", trace, [=](auto* head) { sun_desc(head)->emission = {}; }},
      {"last frame's jitter", "jitter", trace, [=](auto* head) {
         auto& jitter = main_desc(head)->jitterOffsets;
         std::swap(jitter.x, last_jitter[0]);
         std::swap(jitter.y, last_jitter[1]);
       }},
      {"the jitter in clip units", "jitter", trace, [=](auto* head) { main_desc(head)->jitterOffsets.x /= 160.f; main_desc(head)->jitterOffsets.y /= -90.f; }},
      {"the jitter's y turned", "jitter", trace, [=](auto* head) { main_desc(head)->jitterOffsets.y *= -1.f; }},
      {"the jitter by the bounce's size", "jitter", half_size, [=](auto* head) { main_desc(head)->jitterOffsets.x *= 2.f; main_desc(head)->jitterOffsets.y *= 2.f; }},
      {"the texel's middle left out", "jitter", half_size, [=](auto* head) { main_desc(head)->jitterOffsets.x += 0.25f; main_desc(head)->jitterOffsets.y += 0.25f; }},
      {"the same frame index", "the frame index does not go up by one", trace, [=](auto* head) { main_desc(head)->frameIndex = 5; }},
      {"no reset at a cut", "no reset", trace, [=](auto* head) { main_desc(head)->flags = 0; }},
      {"a reset each frame", "reset without a reason", trace, [=](auto* head) { main_desc(head)->flags |= FFX_DENOISER_DISPATCH_RESET; }},
      {"albedo said to be linear", "another flag", trace, [=](auto* head) { main_desc(head)->flags |= FFX_DENOISER_DISPATCH_NON_ENCODED_ALBEDO; }},
      {"a word that is not a number", "a word is not finite", trace, [=](auto* head) { main_desc(head)->jitterOffsets.x = std::numeric_limits<float>::quiet_NaN(); }},
      {"the sun's direction of length 2", "the sun's direction is not of length 1", trace, [=](auto* head) { sun_desc(head)->direction.x *= 2.f; sun_desc(head)->direction.y *= 2.f; sun_desc(head)->direction.z *= 2.f; }},
      {"the sun's radius in degrees", "the sun's radius is no small angle", trace, [=](auto* head) { sun_desc(head)->angularRadius *= 57.2958f; }},
      {"a stretched view", "the view is no turn and step", trace, [=](auto* head) { for (int line = 0; line < 3; ++line) reinterpret_cast<float*>(&main_desc(head)->view)[line * 4] *= 1.1f; }},
      {"the view alone along -z", "view's side", trace, [=](auto* head) { for (int line = 0; line < 4; ++line) reinterpret_cast<float*>(&main_desc(head)->view)[(line * 4) + 2] *= -1.f; }},
      {"the matrices along -z, the depth not", "a depth is broken or behind the camera", trace, [=](auto* head) {
         for (int line = 0; line < 4; ++line) reinterpret_cast<float*>(&main_desc(head)->view)[(line * 4) + 2] *= -1.f;
         for (int column = 0; column < 4; ++column) reinterpret_cast<float*>(&main_desc(head)->projection)[8 + column] *= -1.f;
       }},
      {"a transposed view", "view", trace, [=](auto* head) {
         auto* view = reinterpret_cast<float*>(&main_desc(head)->view);
         for (int line = 0; line < 4; ++line) {
           for (int column = 0; column < line; ++column) std::swap(view[(line * 4) + column], view[(column * 4) + line]);
         }
       }},
      {"the view in world units", "view", campaign, [=](auto* head) { for (int word = 12; word < 15; ++word) reinterpret_cast<float*>(&main_desc(head)->view)[word] /= 25.f; }},
      {"the projection in world units", "projection", campaign, [=](auto* head) { reinterpret_cast<float*>(&main_desc(head)->projection)[14] /= 25.f; }},
      {"the camera's step in world units", "camera delta", campaign, [=](auto* head) { main_desc(head)->cameraPositionDelta.z /= 25.f; }},
      {"the camera's step turned", "camera delta", trace, [=](auto* head) { main_desc(head)->cameraPositionDelta.z *= -1.f; }},
      {"the motion in pixels", "motion scale", trace, [=](auto* head) { main_desc(head)->motionVectorScale.x = 1.f / 320.f; }},
      {"other depth bounds", "depth bounds", trace, [=](auto* head) { main_desc(head)->linearDepthBounds.max = 65504.f; }},
      {"a signal's desc missing", "the chain's signals are not the context's", trace, [=](auto* head) { head->pNext = head->pNext->pNext; }, true},
      {"a signal's desc twice", "a signal twice in the chain", trace, [=](auto* head) {
         again = *reinterpret_cast<ffxDispatchDescDenoiserAmbientOcclusion*>(find(head, FFX_API_DISPATCH_DESC_TYPE_DENOISER_AMBIENT_OCCLUSION));
         again.header.pNext = head->pNext;
         head->pNext = &again.header;
       }, true},
      {"an unknown desc", "an unknown desc in the chain", trace, [=](auto* head) { stranger = {.type = 0x12345, .pNext = head->pNext}; head->pNext = &stranger; }, true},
      {"a texture declared in another state", "the depth is declared in another state", trace, [=](auto* head) { main_desc(head)->linearDepth.state = FFX_API_RESOURCE_STATE_COMPUTE_READ; }, true},
      {"a texture in another state", "the depth is in another state", trace, [=](auto* head) { mock.track(static_cast<ID3D12Resource*>(main_desc(head)->linearDepth.resource), D3D12_RESOURCE_STATE_UNORDERED_ACCESS); }, true},
      {"a texture of another size", "the depth has another size", trace, [=](auto* head) { main_desc(head)->linearDepth = ffxApiGetResourceDX12(wrong_size.Get(), FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ); }, true},
      {"another render size", "the render size is not the context's", trace, [=](auto* head) { main_desc(head)->renderSize.width *= 2; }, true},
      {"the sun's output in R16F", "the sun's output has another format", trace, [=](auto* head) { sun_desc(head)->signal.output = ffxApiGetResourceDX12(wrong_format.Get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS); }, true},
      {"no motion", "the motion is null", trace, [=](auto* head) { main_desc(head)->motionVectors = {}; }, true},
      {"a checkerboard origin", "a checkerboard origin without a checkerboard", trace, [=](auto* head) { sun_desc(head)->signal.checkerboardOrigin = 1; }},
  };
  size_t missed = 0;
  for (const Planted& fault : all) {
    last_jitter[0] = last_jitter[1] = 0.f;
    planted = fault.change;
    const Ran ran = Run(card, fault.cell);
    planted = {};
    const bool caught = ran.faults.contains(fault.caught_by) && ran.stopped == fault.stops;
    missed += (caught ? 0 : 1);
    if (!caught) Line(false, std::format("planted: {} is not caught ({})", fault.name, Told(ran.faults)));
  }
  for (const char* pass : {"uav", "clear", "dispatch"}) {  // told without it: the recorded order alone, never on the card
    dropped = pass;
    const Ran ran = Run(card, trace);
    dropped.clear();
    if (!ran.faults.contains("order of the passes")) {
      ++missed;
      Line(false, std::format("planted: '{}' missing in the order is not caught", pass));
    }
  }
  // A caller's faults, as a wrong request would bring them.
  const auto lying = [&](const std::string& name, const std::string& caught_by, const Cell& cell, const std::function<void(uint32_t, RrgAsk*, RrgRequest*)>& lie) {
    const Ran ran = Run(card, cell, {}, lie);
    if (!ran.faults.contains(caught_by)) {
      ++missed;
      Line(false, std::format("planted: {} is not caught ({})", name, Told(ran.faults)));
    }
  };
  lying("a cut nobody told", "no reset", trace, [](uint32_t, RrgAsk* ask, RrgRequest*) { if (ask != nullptr) ask->cut = false; });
  lying("a cut told each frame", "reset without a reason", trace, [](uint32_t, RrgAsk* ask, RrgRequest*) { if (ask != nullptr) ask->cut = true; });
  lying("no jitter in the request", "jitter", trace, [](uint32_t, RrgAsk*, RrgRequest* request) { if (request != nullptr) request->jitter = {}; });
  lying("the sun away from us", "sun direction", trace, [](uint32_t, RrgAsk*, RrgRequest* request) { if (request != nullptr) request->toward_sun[1] *= -1.f; });
  Cell shown = trace;
  shown.frames = 30;
  shown.cut_at = 0;
  lying("nowhere to write the first picture", "AMD's first picture is wrong", shown, [](uint32_t, RrgAsk*, RrgRequest* request) { if (request != nullptr) request->written[0] = {}; });
  Line(missed == 0, std::format("planted: {} faults, {} not caught", all.size() + 3 + 5, missed));
}

// T4: what AMD refuses.
void ErrorCells(Card* card) {
  const Cell cell = {.name = "errors", .frames = 60};
  for (const int32_t code : {1, 3, 7, MOCK_THROWS}) {
    throwing = code == MOCK_THROWS;
    Ran ran = Run(card, cell, {.versions = 1, .create_at = 1, .create_code = code});
    Line(ran.faults.empty() && ran.shown == 0 && mock.state->creates == 1 && Count(ran.lines, "is off at") == 1, std::format("create gives {}: NRD, one line, no second try ({}; {} creates)", code, Told(ran.faults), mock.state->creates));
    ran = Run(card, cell, {.dispatch_context = 1, .dispatch_at = 1, .dispatch_code = code});
    Line(ran.faults.empty() && ran.shown == 0 && mock.state->dispatches == 1 && mock.state->creates == 1 && Count(ran.lines, "is off for") == 1,
         std::format("the first dispatch gives {}: NRD in the same frame, one line ({}; {} dispatches)", code, Told(ran.faults), mock.state->dispatches));
    ran = Run(card, cell, {.dispatch_context = 1, .dispatch_at = 40, .dispatch_code = code});
    Line(ran.faults.empty() && ran.shown > 20 && mock.state->dispatches == 40 && mock.state->creates == 1 && Count(ran.lines, "is off for") == 1,
         std::format("the 40th dispatch gives {}: NRD in the same frame, one line ({}; shown {})", code, Told(ran.faults), ran.shown));
  }
  throwing = false;
  Ran ran = Run(card, cell, {.versions = 1, .create_at = 1, .create_code = 0});
  Line(ran.faults.empty() && ran.shown == 0 && Has(ran.lines, "it made no context"), std::format("a create that gives OK and no context: NRD ({})", Told(ran.faults)));
  ran = Run(card, cell, {.default_code = 3});
  Line(ran.faults.empty() && ran.shown > 20 && mock.state->creates == 2 && Has(ran.lines, "the shipped one is tried"), std::format("the driver's version refuses, the shipped one runs ({}; {} creates)", Told(ran.faults), mock.state->creates));
  ran = Run(card, cell, {.default_code = 3, .create_at = 2, .create_code = 3});
  Line(ran.faults.empty() && ran.shown == 0 && mock.state->creates == 2, std::format("both refuse: NRD ({}; {} creates)", Told(ran.faults), mock.state->creates));
  ran = Run(card, cell, {.configure_code = 1, .memory_code = 1});
  Line(ran.faults.empty() && ran.shown > 20 && Has(ran.lines, "its messages are not logged") && Has(ran.lines, "its memory unknown, largest light unknown"), std::format("configuration and memory query fail: it runs ({})", Told(ran.faults)));
  Line(!Has(ran.lines, "MB are free"), "no answer about its memory: nothing said about room");
  ran = Run(card, cell, {.memory_mb = 1 << 24});
  Line(ran.faults.empty() && ran.shown == 0 && mock.state->creates == 0 && Count(ran.lines, "is off at") == 1 && Has(ran.lines, ": it needs 16777216 MB"),
       std::format("more memory than the card has: NRD, one line, no create ({}; {} creates)", Told(ran.faults), mock.state->creates));

  // One of our own passes can not be made (its code is 16 wrong bytes): the place is refused once, NRD draws. Each of the three.
  {
    constexpr size_t TRACE = static_cast<size_t>(RrgPlaceKind::TRACE);
    for (const auto& [name, code] : {std::pair{"pack", &passes.pack[TRACE]}, std::pair{"check", &passes.check}, std::pair{"finish", &passes.finish[TRACE]}}) {
      const std::vector<uint8_t> right = std::exchange(*code, std::vector<uint8_t>(16, 0xAB));
      mock.Start({});
      Helper helper(card, NewLibrary(card, folder), cell);
      helper.WaitMade();
      // The debug layer has told of the wrong code: that is no fault. What it says later is.
      if (card->told) card->told->ClearStoredMessages();
      for (uint32_t index = 0; index < cell.frames && helper.Step(); ++index) {
      }
      helper.Close();
      *code = right;
      Line(helper.ran.faults.empty() && helper.ran.shown == 0 && helper.ran.dispatched == 0 && helper.context->State() == RrgState::REFUSED && Count(helper.ran.lines, "is off for") == 1
               && Count(helper.ran.lines, "one of our passes failed") == 1,
           std::format("our {} pass can not be made: NRD, one line ({}; shown {}, {} dispatches, {} lines)", name, Told(helper.ran.faults), helper.ran.shown, helper.ran.dispatched,
                       Count(helper.ran.lines, "one of our passes failed")));
    }
  }

  // One set of signals refused at a size: another one is still asked for there.
  {
    mock.Start({.versions = 1, .create_at = 1, .create_code = 3});
    RrgLibrary* library = NewLibrary(card, folder);
    RrgSets sets;
    Helper first(card, library, cell, &sets);
    first.WaitMade();
    Helper second(card, library, Cell{.name = "errors", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE}, &sets);
    second.WaitMade();
    for (uint32_t index = 0; index < 40; ++index) {
      first.Step();
      second.Step();
    }
    first.Drain();
    first.context->Release();
    second.Close();
    Line(mock.state->creates == 2 && first.ran.shown == 0 && second.ran.last_shown == second.frame && first.ran.faults.empty() && second.ran.faults.empty(),
         std::format("the sun and ambient refused at a size, the bounce of that size runs: {} creates, shown {} and {} ({}; {})", mock.state->creates, first.ran.shown, second.ran.shown, Told(first.ran.faults), Told(second.ran.faults)));
  }
  // The third of three places; the sets of one size are theirs together.
  {
    mock.Start({.dispatch_context = 3, .dispatch_at = 30, .dispatch_code = 3});
    RrgLibrary* library = NewLibrary(card, folder);
    RrgSets sets;
    std::vector<std::unique_ptr<Helper>> places;
    places.push_back(std::make_unique<Helper>(card, library, cell, &sets));
    places.push_back(std::make_unique<Helper>(card, library, Cell{.name = "errors", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .frames = 60}, &sets));
    places.push_back(std::make_unique<Helper>(card, library, Cell{.name = "errors", .kind = RrgPlaceKind::REFLECT, .signals = REFLECTIONS, .frames = 60}, &sets));
    for (const auto& place : places) place->WaitMade();
    for (uint32_t index = 0; index < 60; ++index) {
      for (const auto& place : places) place->Step();
    }
    std::string told;
    bool good = true;
    std::vector<std::string> lines;
    for (const auto& place : places) place->Drain();
    for (const auto& place : places) place->context->Release();
    for (const auto& place : places) {
      place->Close();
      told += std::format("{} shown {}; ", Told(place->ran.faults), place->ran.shown);
      good = good && place->ran.faults.empty();
      lines.insert(lines.end(), place->ran.lines.begin(), place->ran.lines.end());
    }
    good = good && places[0]->ran.last_shown == places[0]->frame && places[1]->ran.last_shown == places[1]->frame && places[2]->ran.last_shown < places[2]->frame - 20;
    Line(good && Count(lines, "is off for reflections") == 1, "the third place's 30th dispatch fails: it goes to NRD, the others go on with new textures (" + told + ")");
  }
  // Between Begin and Record of one place another one of its size fails.
  {
    mock.Start({.dispatch_context = 2, .dispatch_at = 2, .dispatch_code = 3});
    RrgLibrary* library = NewLibrary(card, folder);
    RrgSets sets;
    Helper first(card, library, cell, &sets);
    first.WaitMade();
    for (uint32_t index = 0; index < 20; ++index) first.Step();
    Helper second(card, library, Cell{.name = "errors", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .frames = 60}, &sets);
    second.WaitMade();  // its first dispatch
    second.Drain();
    bool failed = false;
    first.lie = [&](uint32_t, RrgAsk* ask, RrgRequest*) {
      if (ask != nullptr || failed) return;
      failed = true;  // after this place's Begin, on a list of its own that never runs
      second.frame = first.frame - 1;
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList> list;
      card->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf()));
      card->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(list.GetAddressOf()));
      const std::array<float, 16> rows = first.stage.camera.Rows();
      const RrgDecision decision = second.context->Begin({.frame = first.frame, .asked = true, .size = second.stage.grid, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .view_projection = rows.data(), .previous_view_projection = rows.data()});
      if (!decision.dispatch) {
        first.Fault("the second place did not begin");
        return;
      }
      second.context->Record({.list = list.Get(), .fence = card->fence, .value = card->value + 1, .render_size = second.stage.cell.render, .positions = second.stage.positions.View(), .sun = second.stage.sun.View(),
                              .inputs = {second.stage.normals.View(), second.stage.roughness.View(), second.stage.diffuse_albedo.View(), second.stage.specular_albedo.View(), second.stage.motion.View(),
                                         second.stage.first.View(), second.stage.second.View()},
                              .written = {second.stage.first.View(), {}}});
      list->Close();
    };
    for (uint32_t index = 0; index < 20; ++index) first.Step();
    second.ran.faults.clear();
    second.context->Release();
    first.Close();
    Line(first.ran.faults.empty() && failed && first.ran.last_shown == first.frame && first.ran.shown >= 20, std::format("another place spoils the set between Begin and Record: NRD for that frame ({}; shown {})", Told(first.ran.faults), first.ran.shown));
  }
  // The dispatch closes the caller's list: the scene is lost, the session goes on with NRD.
  for (const int32_t at : {3, 30}) {
    mock.Start({.dispatch_context = 1, .close_at = at});
    RrgLibrary* library = NewLibrary(card, folder);
    auto helper = std::make_unique<Helper>(card, library, cell);
    helper->WaitMade();
    if (card->told) card->told->ClearStoredMessages();
    bool ended = false;
    for (uint32_t index = 0; index < 60 && !ended; ++index) ended = !helper->Step();
    card->Wait(card->value);
    const bool in_it = helper->context->LastDispatch() > card->fence->GetCompletedValue();
    const bool early = helper->context->LastFirstFrame() > card->fence->GetCompletedValue();
    library->SceneLost(card->device.Get(), "a request was not recorded", early, 0x80004005, true);
    if (card->told) card->told->ClearStoredMessages();
    const uint32_t bits = library->Bits();
    helper->Close();
    helper = std::make_unique<Helper>(card, library, cell);  // the next scene
    for (uint32_t index = 0; index < 20; ++index) helper->Step();
    helper->Close();
    Line(ended && in_it && early == (at == 3) && ((bits & RRG_OK_STOPPED) != 0) == early && !library->CanRun() && helper->ran.shown == 0 && helper->ran.faults.empty() && mock.state->creates == 1,
         std::format("dispatch {} closes the list: lost scene, first frames {}, bit 512 {}; the next scene runs NRD ({})", at, early, (bits & RRG_OK_STOPPED) != 0, Told(helper->ran.faults)));
  }
}

// T11: the pictures nobody may see, and those that get a line.
void PictureCells(Card* card) {
  const Cell trace = {.name = "sun and ambient", .render = {640, 360}, .frames = 130, .path = Path::STILL};
  const Cell bounce = {.name = "bounce", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE, .render = {640, 360}, .frames = 130, .path = Path::STILL};
  const Cell reflect = {.name = "reflections", .kind = RrgPlaceKind::REFLECT, .signals = REFLECTIONS, .render = {640, 360}, .frames = 130, .path = Path::STILL};
  // AMD's pictures are wrong here by plan: the driver compares only NRD's.
  const auto without_pictures = [](Faults faults) {
    faults.erase("AMD's first picture is wrong");
    faults.erase("AMD's second picture is wrong");
    return faults;
  };
  // Frozen may be off too, a line each.
  const std::array<std::pair<MockPicture, const char*>, 3> bad = {{{MockPicture::BLACK, "black"}, {MockPicture::NOT_A_NUMBER, "not a number"}, {MockPicture::ALL_LIT, "all lit"}}};
  for (const Cell& cell : {trace, bounce, reflect}) {
    for (const auto& [picture, name] : bad) {
      if (picture == MockPicture::ALL_LIT && cell.kind == RrgPlaceKind::BOUNCE) continue;  // a light has no "open"
      Ran ran = Run(card, cell, {.picture = static_cast<int32_t>(picture)});
      Line(without_pictures(ran.faults).empty() && ran.shown == 0 && Has(ran.lines, "its picture is broken"), std::format("{}, {} from the start: never shown ({})", cell.name, name, Told(ran.faults)));
      // From frame 100 on.
      mock.Start({});
      Helper helper(card, NewLibrary(card, folder), cell);
      helper.WaitMade();
      while (helper.frame < 100) helper.Step();
      const bool was_shown = helper.ran.last_shown == helper.frame;
      const uint32_t from = helper.frame;
      mock.state->plan.picture = static_cast<int32_t>(picture);
      while (helper.frame < from + 60) helper.Step();
      helper.Close();
      ran = helper.ran;
      Line(was_shown && without_pictures(ran.faults).empty() && ran.last_shown - from <= 24, std::format("{}, {} once shown: NRD after {} frames ({})", cell.name, name, ran.last_shown - from, Told(without_pictures(ran.faults))));
    }
    const std::array<std::pair<MockPicture, const char*>, 3> odd = {{{MockPicture::FROZEN, "it stands still"}, {MockPicture::BRIGHT, "x its rays'"}, {MockPicture::SHIFTED, "apart"}}};
    for (const auto& [picture, name] : odd) {
      if (picture == MockPicture::BRIGHT && cell.kind == RrgPlaceKind::TRACE) continue;  // a share four times as large is all lit
      const Ran ran = Run(card, cell, {.picture = static_cast<int32_t>(picture)});
      Line(without_pictures(ran.faults).empty() && ran.shown > 60 && Count(ran.lines, "looks off") <= 2 && Has(ran.lines, name), std::format("{}, picture {}: shown, one line ({})", cell.name, static_cast<int32_t>(picture), Told(without_pictures(ran.faults))));
      if (!Has(ran.lines, name)) {
        for (const std::string& line : ran.lines) std::printf("  %s\n", line.c_str());
      }
    }
    const Ran ran = Run(card, cell);
    Line(ran.faults.empty() && !Has(ran.lines, "looks off") && ran.shown > 60, std::format("{}, a good picture: no line ({})", cell.name, Told(ran.faults)));
    // The rays handed back: what the player would see is noise.
    const Ran raw = Run(card, cell, {.picture = static_cast<int32_t>(MockPicture::RAW)});
    Line(without_pictures(raw.faults).empty() && raw.shown == 0 && Has(raw.lines, "is its rays, not denoised"), std::format("{}, the rays themselves: never shown ({})", cell.name, Told(raw.faults)));
    // The last picture again and again while the camera turns.
    Cell turning = cell;
    turning.path = Path::TURN;
    mock.Start({});
    Helper helper(card, NewLibrary(card, folder), turning);
    helper.WaitMade();
    while (helper.frame < 100) helper.Step();
    const bool silent = !Has(helper.ran.lines, "looks off");
    mock.state->plan.picture = static_cast<int32_t>(MockPicture::LAST_AGAIN);
    while (helper.frame < 124) helper.Step();
    helper.Close();
    Line(silent && without_pictures(helper.ran.faults).empty() && Count(helper.ran.lines, "it stands still") == 1, std::format("{}, the last picture again from frame 100 on: a line within 24 frames ({})", cell.name, Told(without_pictures(helper.ran.faults))));
  }
  // A land battle's reflections: few pixels hold their light, the occlusion of all others is good.
  {
    Cell land = reflect;
    land.name = "reflections on land";
    land.few_smooth = true;
    const Ran good = Run(card, land);
    Line(good.faults.empty() && !Has(good.lines, "looks off") && good.first_shown != 0 && good.first_shown <= good.made_at + 20, std::format("{}, a good picture: AMD's from frame {} ({})", land.name, good.first_shown - good.made_at, Told(good.faults)));
    const Ran black = Run(card, land, {.picture = static_cast<int32_t>(MockPicture::BLACK_LIGHT)});
    Line(without_pictures(black.faults).empty() && black.shown == 0 && Has(black.lines, "the light is black"), std::format("{}, the light alone black: never shown ({})", land.name, Told(black.faults)));
  }
}

// The library's gate, and what goes on beside a slow or changing one.
void LibraryCells(Card* card) {
  mock.Start({.versions = 0});
  RrgLibrary* library = NewLibrary(card, folder);
  Line(!library->CanRun() && library->Bits() == 0 && In(library->Reason(), "has none") && Has(library->TakeReport(), "AMD error: mock: why this card has none"),
       "no version in the query, AMD's own reason in the log: " + library->Reason());
  mock.Start({.query_code = 3});
  library = NewLibrary(card, folder);
  Line(!library->CanRun() && In(library->Reason(), "query failed"), "the query fails: " + library->Reason());
  library = NewLibrary(card, folder / L"nowhere");
  Line(!library->CanRun() && In(library->Reason(), "is not next to the helper"), "no DLLs: " + library->Reason());
  library = NewLibrary(card, folder / L"without_dispatch");
  Line(!library->CanRun() && In(library->Reason(), "not the expected one"), "a missing function: " + library->Reason());
  mock.Start({});
  library = NewLibrary(card, folder);
  const std::vector<std::string> lines = library->TakeReport();
  Line(library->CanRun() && library->Bits() == RRG_OK_CAN_RUN && Has(lines, "1.3.0 *, 1.2.1"), "the versions' names are copied: " + (lines.empty() ? std::string("no line") : lines.back()));

  // AMD's other effects through the stand-in: the FSR upscaler's versions come from AMD's own loader.
  ffxFunctions functions = {};
  ffxLoadFunctions(&functions, GetModuleHandleW((folder / L"amd_fidelityfx_loader_dx12.dll").c_str()));
  uint64_t count = 0;
  ffxQueryDescGetVersions query = {.header = {.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS}, .createDescType = FFX_API_EFFECT_ID_UPSCALE, .device = card->device.Get(), .outputCount = &count};
  const ffxReturnCode_t code = functions.Query(nullptr, &query.header);
  Line(code == FFX_API_RETURN_OK && count != 0, std::format("another effect goes to AMD's real loader (code {}, {} upscalers)", code, count));

  // A start of 1.5 s: no frame waits for it, and the marks hold.
  {
    const std::filesystem::path marker = folder / L"slow.mark";
    std::error_code ignored;
    std::filesystem::remove(marker, ignored);
    mock.Start({});
    library = NewLibrary(card, folder, marker);
    Helper steady(card, library, Cell{.name = "slow", .frames = 60});
    steady.WaitMade();
    for (uint32_t index = 0; index < 20; ++index) steady.Step();
    mock.state->plan.create_ms = 1500;
    Helper beside(card, library, Cell{.name = "slow", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE});
    beside.Step();
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    steady.times.clear();
    bool marked = true;
    bool counted = true;
    for (uint32_t index = 0; index < 60 && beside.context->State() == RrgState::MAKING; ++index) {
      steady.Step();
      beside.Step();
      marked = marked && (word & static_cast<LONG>(RRG_OK_INSIDE)) != 0;
      const std::vector<uint8_t> bytes = ReadAll(marker);
      const auto* file = reinterpret_cast<const RrgMarkerFile*>(bytes.data());
      if (beside.context->State() == RrgState::MAKING) {
        counted = counted && bytes.size() == sizeof(RrgMarkerFile) && file->running[static_cast<size_t>(RrgStep::CREATE)] == 1 && file->running[static_cast<size_t>(RrgStep::DISPATCH)] == 0;
      }
      if (index >= 20) break;
    }
    mock.state->plan.create_ms = 0;
    beside.Drain();
    beside.context->Release();
    steady.Close();
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    Line(steady.ran.faults.empty() && marked && counted && steady.ran.slowest_ms < 50. && (word & static_cast<LONG>(RRG_OK_INSIDE)) == 0,
         std::format("a slow start beside another place's frames: marks {} and {}, frames {:.2f} ms, slowest {:.2f} ({})", marked, counted, steady.ran.usual_ms, steady.ran.slowest_ms, Told(steady.ran.faults)));
  }
  // The helper ends while a start runs: the marker holds nothing, neither then nor once the start came back.
  {
    const std::filesystem::path marker = folder / L"ended.mark";
    std::error_code ignored;
    std::filesystem::remove(marker, ignored);
    mock.Start({});
    library = NewLibrary(card, folder, marker);
    mock.state->plan.create_ms = 500;
    Helper helper(card, library, Cell{.name = "ended"});
    helper.Step();
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    const auto create_count = [&] {
      const std::vector<uint8_t> bytes = ReadAll(marker);
      return (bytes.size() == sizeof(RrgMarkerFile) ? int{reinterpret_cast<const RrgMarkerFile*>(bytes.data())->running[static_cast<size_t>(RrgStep::CREATE)]} : -1);
    };
    const int before = create_count();
    library->EndsOrdinarily();
    const int ended = create_count();
    helper.WaitMade();
    const int after = create_count();
    mock.state->plan.create_ms = 0;
    helper.Close();
    Line(before == 1 && ended == 0 && after == 0, std::format("the helper ends beside a start: the marker's count {}, {}, {}", before, ended, after));
  }
  // A scene lost in AMD's first frames: a stall leaves the mark (the card's reset may still come), a counted loss is the verdict.
  for (const bool counts : {false, true}) {
    const std::filesystem::path marker = folder / L"stall.mark";
    std::error_code ignored;
    std::filesystem::remove(marker, ignored);
    mock.Start({.dispatch_context = 1, .close_at = 3});
    library = NewLibrary(card, folder, marker);
    Helper helper(card, library, Cell{.name = "stall"});
    helper.WaitMade();
    bool ended = false;
    for (uint32_t index = 0; index < 60 && !ended; ++index) ended = !helper.Step();
    card->Wait(card->value);
    const bool early = helper.context->LastFirstFrame() > card->fence->GetCompletedValue();
    library->SceneLost(card->device.Get(), "a stall", early, 0, counts);
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    if (card->told) {
      card->told->ClearStoredMessages();
    }
    const std::vector<uint8_t> bytes = ReadAll(marker);
    const auto* file = reinterpret_cast<const RrgMarkerFile*>(bytes.data());
    const bool whole = bytes.size() == sizeof(RrgMarkerFile);
    const int marked = (whole ? int{file->running[static_cast<size_t>(RrgStep::FIRST_FRAMES)]} : -1);
    const int verdict = (whole ? int{file->verdict} : -1);
    helper.Close();
    Line(ended && early && (marked != 0) == !counts && marked >= 0 && verdict == static_cast<int>(counts ? RrgStep::SCENE_LOST : RrgStep::NONE),
         std::format("first frames lost by a {}: the marker's count {}, verdict {}", (counts ? "counted loss" : "stall"), marked, verdict));
  }
  // AMD's own checks run with Log Details alone.
  for (const bool details : {false, true}) {
    mock.Start({});
    Helper helper(card, NewLibrary(card, folder, {}, 1, details), Cell{.name = "details"});
    helper.WaitMade();
    helper.Close();
    Line(mock.state->creates == 1 && mock.state->create_flags == (details ? static_cast<uint32_t>(FFX_DENOISER_ENABLE_VALIDATION) : 0u) && helper.ran.faults.empty(),
         std::format("Log Details {}: a context's flags {} ({})", (details ? "on" : "off"), mock.state->create_flags, Told(helper.ran.faults)));
  }
  // Resizes, the row moved, idle.
  {
    mock.Start({});
    library = NewLibrary(card, folder);
    Cell cell = {.name = "sizes"};
    Helper helper(card, library, cell);
    helper.WaitMade();
    for (uint32_t index = 0; index < 20; ++index) helper.Step();
    for (uint32_t size = 0; size < 20; ++size) {
      cell.render = {(size % 2 != 0 ? 320u : 256u) + (size * 2), 180};
      helper.SetCell(cell);
      for (uint32_t index = 0; index < 4; ++index) helper.Step();
    }
    helper.WaitMade();
    for (uint32_t index = 0; index < 20; ++index) helper.Step();
    const bool resized = helper.ran.last_shown == helper.frame && mock.state->creates == 21;
    const uint32_t off_from = helper.frame;
    helper.Step(false);
    const bool off = helper.ran.last_shown == off_from && helper.context->State() == RrgState::OFF;
    helper.Step();
    const bool back = helper.context->State() == RrgState::WARM && mock.state->creates == 21;
    for (uint32_t index = 0; index < 20; ++index) helper.Step();
    for (uint32_t index = 0; index < 125; ++index) helper.Step(false);
    for (int tries = 0; tries < 200 && mock.state->destroyed != mock.state->made; ++tries) std::this_thread::sleep_for(std::chrono::milliseconds{5});
    const bool idle = mock.state->destroyed == mock.state->made;
    helper.Close();
    Line(helper.ran.faults.empty() && resized && off && back && idle, std::format("20 sizes: {}; the row away and back: {}, {}; unused for 120 frames = given back: {} ({})", resized, off, back, idle, Told(helper.ran.faults)));
  }
  // Refused, then the row moved: asked again.
  {
    mock.Start({.dispatch_context = 1, .dispatch_at = 1, .dispatch_code = 1});
    library = NewLibrary(card, folder);
    Helper helper(card, library, Cell{.name = "forgiven"});
    helper.WaitMade();
    for (uint32_t index = 0; index < 300; ++index) helper.Step();
    const bool sticky = helper.ran.shown == 0 && mock.state->creates == 1;
    helper.Step(false);
    helper.Step();
    helper.WaitMade();
    for (uint32_t index = 0; index < 20; ++index) helper.Step();
    helper.Close();
    Line(helper.ran.faults.empty() && sticky && helper.ran.last_shown == helper.frame, std::format("refused for 300 frames ({}), after the row was moved it runs ({})", sticky, Told(helper.ran.faults)));
  }
  // Given back while the card still has its last frame: nothing goes before the fence says so. (That frame is never handed over,
  // so a fault here can't hurt the card.)
  {
    mock.Start({});
    library = NewLibrary(card, folder);
    Helper helper(card, library, Cell{.name = "in flight"});
    helper.WaitMade();
    for (uint32_t index = 0; index < 12; ++index) helper.Step();
    helper.held = true;
    helper.Step();
    helper.context->Release();
    std::this_thread::sleep_for(std::chrono::milliseconds{150});
    const bool waits = mock.state->destroyed == 0;
    ++card->value;
    card->queue->Signal(card->fence.Get(), card->value);
    helper.Close();
    Line(waits && helper.ran.faults.empty(), std::format("a context the card still has: destroyed only after its fence value: {} ({})", waits, Told(helper.ran.faults)));
  }
  // Two places of one size: the second took the shared textures and never recorded (no guides yet). At a resize the first goes
  // first, so the second gives the textures back, while the card still has the first one's frame. (That frame is never handed
  // over and all others are done, so a fault here can't hurt the card.)
  {
    mock.Start({});
    library = NewLibrary(card, folder);
    RrgSets sets;
    Helper first(card, library, Cell{.name = "shared"}, &sets);
    Helper second(card, library, Cell{.name = "shared", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE}, &sets);
    second.lie = [](uint32_t, RrgAsk* ask, RrgRequest*) {
      if (ask != nullptr) ask->on_nrd = true;
    };
    first.WaitMade();
    second.WaitMade();
    for (uint32_t index = 0; index < 4; ++index) first.Step();
    std::vector<ComPtr<ID3D12Resource>> shared;
    planted = [&](ffxDispatchDescHeader* head) {
      const auto* desc = reinterpret_cast<const ffxDispatchDescDenoiser*>(head);
      for (const FfxApiResource& resource : {desc->linearDepth, desc->motionVectors, desc->normals, desc->specularAlbedo, desc->diffuseAlbedo}) shared.emplace_back(static_cast<ID3D12Resource*>(resource.resource));
    };
    first.held = true;
    first.Step();
    planted = {};
    card->Wait(card->value);
    const uint32_t ran_second = second.ran.dispatched;
    first.context->Release();
    second.context->Release();
    // Held by somebody beside this test.
    const auto held = [&] {
      return static_cast<size_t>(std::ranges::count_if(shared, [](const ComPtr<ID3D12Resource>& texture) {
        texture->AddRef();
        return texture->Release() > 1;
      }));
    };
    std::this_thread::sleep_for(std::chrono::milliseconds{150});
    const size_t before = held();
    ++card->value;
    card->queue->Signal(card->fence.Get(), card->value);
    for (int tries = 0; tries < 200 && held() != 0; ++tries) std::this_thread::sleep_for(std::chrono::milliseconds{5});
    const size_t after = held();
    first.Close();
    Line(shared.size() == 5 && ran_second == 0 && before == 5 && after == 0 && first.ran.faults.empty(),
         std::format("a place that never recorded gives the shared textures back: {} of {} live until the fence value, {} after it ({})", before, shared.size(), after, Told(first.ran.faults)));
  }
  // A card lost after a resize: the work of the context given back still counts, and as a first frame where it was one.
  for (const uint32_t frames : {0u, 12u}) {
    mock.Start({});
    library = NewLibrary(card, folder);
    Helper helper(card, library, Cell{.name = "lost after a resize"});
    helper.WaitMade();
    for (uint32_t index = 0; index < frames; ++index) helper.Step();
    helper.held = true;
    helper.Step();
    card->Wait(card->value);
    helper.context->Release();
    const uint64_t completed = card->fence->GetCompletedValue();
    const bool in_it = helper.context->LastDispatch() > completed;
    const bool early = helper.context->LastFirstFrame() > completed;
    ++card->value;
    card->queue->Signal(card->fence.Get(), card->value);
    helper.Close();
    Line(in_it && early == (frames == 0) && helper.ran.faults.empty(), std::format("given back after {} more frames with one on the card: AMD's work in it {}, a first frame {} ({})", frames, in_it, early, Told(helper.ran.faults)));
  }
  // The check of "destroyed before the card was done": told a later value than the library knows.
  {
    mock.Start({});
    library = NewLibrary(card, folder);
    Helper helper(card, library, Cell{.name = "early"});
    helper.WaitMade();
    helper.lie = [&](uint32_t, RrgAsk*, RrgRequest* request) {
      if (request != nullptr) request->value = 1;
    };
    // The fence is far past 1 already, so the library ends the context at once; the mock holds the list's true value.
    const auto fence = card->fence;
    helper.Step();
    ComPtr<ID3D12Fence> still;
    card->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(still.GetAddressOf()));
    mock.state->fence = still.Get();
    helper.Drain();
    helper.context->Release();
    for (int tries = 0; tries < 200 && mock.state->destroyed != mock.state->made; ++tries) std::this_thread::sleep_for(std::chrono::milliseconds{5});
    helper.Close();
    Line(helper.ran.faults.contains("destroyed before the card was done with it"), "planted: a context destroyed too early is caught");
    mock.state->fence = nullptr;
  }
}

// What a host does with it: places that hold nothing for a while, a row that moves, requests that end early (review c's cells).
void HostCells(Card* card) {
  const Cell trace = {.name = "host"};
  const Cell bounce = {.name = "host", .kind = RrgPlaceKind::BOUNCE, .signals = RRG_SIGNAL_INDIRECT_DIFFUSE};
  const auto sleep = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds{ms}); };
  // The sun's and the ambient's rows are off, AMD's row stands: the trace place holds nothing.
  const auto nothing_held = [](uint32_t, RrgAsk* ask, RrgRequest*) {
    if (ask == nullptr) return;
    ask->signals = 0;
    ask->row_moved = false;
  };
  for (const bool asked : {false, true}) {
    const char* how = (asked ? "asked without signals" : "not asked");
    // The last helper stopped in a create, the game alive.
    {
      const std::filesystem::path marker = folder / L"host.mark";
      std::error_code ignored;
      std::filesystem::remove(marker, ignored);
      {
        RrgMarker last;
        std::string error;
        LARGE_INTEGER driver = {};
        card->adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver);
        last.Open(marker, static_cast<uint64_t>(driver.QuadPart), 1, 5, &error);
        last.Raise(RrgStep::CREATE);
      }
      mock.Start({});
      RrgLibrary* library = NewLibrary(card, folder, marker, 5);
      const uint32_t bits = library->Bits();
      RrgSets sets;
      Helper first(card, library, trace, &sets);
      Helper second(card, library, bounce, &sets);
      first.lie = nothing_held;
      for (int index = 0; index < 40; ++index) {
        first.Step(asked);
        second.Step();
        sleep(2);
      }
      const uint32_t after = library->Bits();
      first.context->Release();
      second.Close();
      Line(mock.state->creates == 0 && (bits & after & RRG_OK_STOPPED) != 0 && second.ran.faults.empty(),
           std::format("the last helper stopped in a create, the trace place {}: bits {} then {}, {} creates, the bounce shown {} ({})", how, bits, after, mock.state->creates, second.ran.shown, Told(second.ran.faults)));
    }
    // Every create is refused.
    {
      mock.Start({.versions = 1, .create_at = -1, .create_code = 3});
      RrgLibrary* library = NewLibrary(card, folder);
      RrgSets sets;
      Helper first(card, library, trace, &sets);
      Helper second(card, library, bounce, &sets);
      first.lie = nothing_held;
      for (int index = 0; index < 100; ++index) {
        first.Step(asked);
        second.Step();
        sleep(2);
      }
      const size_t lines = Count(first.ran.lines, "is off at") + Count(second.ran.lines, "is off at");
      first.context->Release();
      second.Close();
      Line(mock.state->creates == 1 && lines == 1 && second.ran.faults.empty(),
           std::format("every create refused, the trace place {}: {} creates and {} lines in 100 frames ({})", how, mock.state->creates, lines, Told(second.ran.faults)));
    }
  }
  // Refused while the row stood elsewhere; it comes back before the context is given back.
  {
    mock.Start({.versions = 1, .create_at = 1, .create_code = 3, .create_ms = 150});
    Helper helper(card, NewLibrary(card, folder), trace);
    helper.Step();
    for (int tries = 0; tries < 80 && !Has(helper.ran.lines, "is off at"); ++tries) {
      helper.Step(false);
      sleep(5);
    }
    const bool told = Has(helper.ran.lines, "is off at");
    helper.Step(false);
    helper.Step(false);
    for (int index = 0; index < 200; ++index) {
      helper.Step();
      sleep(1);
    }
    helper.Close();
    Line(told && mock.state->creates == 2 && helper.ran.last_shown == helper.frame && helper.ran.faults.empty(),
         std::format("refused while the row was away, asked again when it is back: {} creates, shown {} of 200 ({})", mock.state->creates, helper.ran.shown, Told(helper.ran.faults)));
  }
  // A shown place whose requests stop: the host's call each trace gives it back alone; asked again, it is made again.
  {
    mock.Start({});
    Helper helper(card, NewLibrary(card, folder), trace);
    helper.WaitMade();
    for (int index = 0; index < 30; ++index) helper.Step();
    helper.Drain();
    helper.context->ReleaseUnused(helper.frame + RRG_IDLE_FRAMES);
    const bool kept = helper.context->State() == RrgState::SHOWN;
    helper.context->ReleaseUnused(helper.frame + RRG_IDLE_FRAMES + 1);
    for (int tries = 0; tries < 200 && mock.state->destroyed == 0; ++tries) sleep(5);
    const bool given_back = mock.state->destroyed == 1 && helper.context->State() == RrgState::OFF;
    helper.WaitMade();
    for (int index = 0; index < 30; ++index) helper.Step();
    helper.Close();
    Line(kept && given_back && mock.state->creates == 2 && helper.ran.last_shown == helper.frame && helper.ran.faults.empty(),
         std::format("a place without requests: kept {} frames {}, then given back {}, {} creates ({})", RRG_IDLE_FRAMES, kept, given_back, mock.state->creates, Told(helper.ran.faults)));
  }
  // A request ends between Begin and Record: a frame of a shown place, then the last frame of the first check.
  {
    mock.Start({});
    Helper helper(card, NewLibrary(card, folder), trace);
    helper.WaitMade();
    for (int index = 0; index < 20; ++index) helper.Step();
    helper.skip = true;
    helper.Step();
    helper.skip = false;
    for (int index = 0; index < 3; ++index) helper.Step();
    helper.Close();
    Line(helper.ran.faults.empty(), std::format("one frame without Record: a reset in the next ({})", Told(helper.ran.faults)));
  }
  {
    mock.Start({});
    Helper helper(card, NewLibrary(card, folder), trace);
    helper.WaitMade();
    while (helper.ran.dispatched < 7 && helper.Step()) {
    }
    helper.skip = true;
    helper.Step();
    helper.skip = false;
    const uint32_t from = helper.frame;
    for (int index = 0; index < 100; ++index) helper.Step();
    helper.Close();
    Line(helper.ran.first_shown > from && helper.ran.first_shown < from + 16 && helper.ran.faults.empty(),
         std::format("the first check's last frame without Record: shown {} frames later ({})", static_cast<int32_t>(helper.ran.first_shown - from), Told(helper.ran.faults)));
  }
  // The object goes without Release (the card is done with it).
  {
    mock.Start({});
    RrgLibrary* library = NewLibrary(card, folder);
    Helper helper(card, library, trace);
    helper.WaitMade();
    for (int index = 0; index < 5; ++index) helper.Step();
    helper.Drain();
    helper.context.reset();
    for (int tries = 0; tries < 60 && mock.state->destroyed == 0; ++tries) sleep(5);
    Line(mock.state->made == 1 && mock.state->destroyed == 1 && mock.state->faults[0].count == 0, std::format("let go without Release: {} of {} contexts ended", mock.state->destroyed, mock.state->made));
    static_cast<void>(library->DropDevice(card->device.Get()));
  }
  // The stand-in says a line of 1505 letters in each dispatch; a line is told once a process.
  {
    const std::scoped_lock lock(rrg_messages.mutex);
    const auto kept = std::ranges::find_if(rrg_messages.lines, [](const std::string& line) { return In(line, "long:"); });
    const size_t letters = (kept != rrg_messages.lines.end() ? kept->size() : 0);
    Line(letters > 500 && letters < 540, std::format("a line of 1505 letters out of a dispatch: {} kept", letters));
  }
}

int Child(int argc, wchar_t** argv) {
  if (argc != 6) return 2;
  const std::filesystem::path marker = argv[3];
  const auto session = static_cast<uint64_t>(_wtoi(argv[4]));
  const int frames = _wtoi(argv[5]);
  Card card;
  if (!passes.Load() || !card.Create(false)) return 2;
  RrgLibrary* library = NewLibrary(&card, folder, marker, session);
  std::this_thread::sleep_for(std::chrono::milliseconds{500});  // an earlier stop is a reason before the rest of the gate is through
  const bool loaded = GetModuleHandleW((folder / L"amd_fidelityfx_loader_dx12.dll").c_str()) != nullptr;
  std::printf("loaded %d, can run %d, bits %u, %s\n", loaded, library->CanRun(), library->Bits(), library->Reason().c_str());
  if (loaded && mock.Load(folder)) {
    rrg_test_hooks = Hooks();
    const bool asked = library->CanRun();
    Helper helper(&card, library, Cell{.name = "child"});
    if (asked) helper.WaitMade();
    for (int index = 0; index < frames; ++index) {
      helper.Step(asked);
      std::this_thread::sleep_for(std::chrono::milliseconds{(index % 10 == 9 ? 30 : 0)});  // the first frames' waits end
    }
    helper.Close();
    std::printf("shown %u, %s\n", helper.ran.shown, Told(helper.ran.faults).c_str());
  }
  return 0;
}

struct ChildRan {
  DWORD code = 0;
  std::string text;
};
ChildRan StartChild(const std::wstring& arguments, const char* plan) {
  std::array<wchar_t, MAX_PATH> self = {};
  GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));
  const std::filesystem::path out = folder / L"child.txt";
  SECURITY_ATTRIBUTES inherit = {.nLength = sizeof(inherit), .bInheritHandle = TRUE};
  const HANDLE file = CreateFileW(out.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  SetEnvironmentVariableA("RENODX_RRG_MOCK", plan);
  STARTUPINFOW startup = {.cb = sizeof(startup), .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = file, .hStdError = file};
  PROCESS_INFORMATION process = {};
  std::wstring line = L"\"" + std::wstring(self.data()) + L"\" " + arguments;
  ChildRan ran = {.code = 1000};
  if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
    if (WaitForSingleObject(process.hProcess, 60000) == WAIT_TIMEOUT) TerminateProcess(process.hProcess, 1001);
    WaitForSingleObject(process.hProcess, 5000);
    GetExitCodeProcess(process.hProcess, &ran.code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
  CloseHandle(file);
  SetEnvironmentVariableA("RENODX_RRG_MOCK", nullptr);
  const std::vector<uint8_t> bytes = ReadAll(out);
  ran.text.assign(bytes.begin(), bytes.end());
  std::ranges::replace(ran.text, '\n', '|');
  std::erase(ran.text, '\r');
  return ran;
}

// T6: the helper's process ends inside AMD's code.
void ChildCells() {
  const std::filesystem::path marker = folder / L"child.mark";
  const auto fresh = [&] {
    std::error_code ignored;
    std::filesystem::remove(marker, ignored);
  };
  const auto start = [&](const char* plan, int session, int frames = 40) {
    return StartChild(std::format(L"child \"{}\" \"{}\" {} {}", folder.wstring(), marker.wstring(), session, frames), plan);
  };
  fresh();
  ChildRan ran = start("", 1);
  Line(ran.code == 0 && In(ran.text, "can run 1") && In(ran.text, "no fault") && !In(ran.text, "shown 0,"), "child: an ordinary life: " + ran.text);
  ran = start("", 1);
  Line(ran.code == 0 && In(ran.text, "can run 1"), "child: and the next");
  for (const MockEnd where : {MockEnd::LOAD, MockEnd::QUERY}) {
    fresh();
    ran = start(std::format("end_in={}", static_cast<int>(where)).c_str(), 1);
    bool good = ran.code == 99;
    for (int again = 0; again < 3; ++again) {
      ran = start("", 1);
      good = good && ran.code == 0 && In(ran.text, "loaded 0") && In(ran.text, "can run 0, bits 512");
    }
    Line(good, std::format("child: it ends in {}: the next three starts don't load it: {}", (where == MockEnd::LOAD ? "the load" : "the query"), ran.text));
  }
  struct End {
    const char* name;
    const char* plan;
    int next_session;
    bool stopped;
  };
  // The first dispatch falls into the context's first frames; by the 60th they are over.
  for (const End& end : {End{"the first create", "end_in=3", 1, true}, End{"the first create, the game gone too", "end_in=3", 2, false}, End{"the first dispatch", "end_in=4", 1, true},
                         End{"the first dispatch, the game gone too", "end_in=4", 2, false}, End{"the 60th dispatch, the game alive", "end_in=4 end_at=60", 1, true},
                         End{"the 60th dispatch, the game gone too", "end_in=4 end_at=60", 2, false}, End{"a destroy", "end_in=5", 1, true}}) {
    fresh();
    ran = start(end.plan, 1, 80);
    const bool ended = ran.code == 99;
    ran = start("", end.next_session);
    Line(ended && ran.code == 0 && In(ran.text, end.stopped ? "can run 0, bits 528" : "can run 1, bits 16"), std::format("child: it ends in {}: {}", end.name, ran.text));
  }
  ran = StartChild(std::format(L"removed \"{}\"", folder.wstring()), "");
  Line(ran.code == 0, "child: a device given back and made again: " + ran.text);
}

// T7's part without a real removal: DropDevice leaves nothing that holds the device.
int Removed() {
  if (!passes.Load() || !mock.Load(folder)) return 2;
  rrg_test_hooks = Hooks();
  RrgLibrary* library = nullptr;
  uint32_t shown = 0;
  for (int life = 0; life < 2; ++life) {
    Card card;
    if (!card.Create(false)) return 2;
    mock.Start({});
    if (library == nullptr) {
      library = NewLibrary(&card, folder);
    } else {
      library->Ask(card.device, card.adapter.Get());
      if (library->CanRun()) return 8;  // the last device's answer
      for (int tries = 0; tries < 2000 && !library->CanRun(); ++tries) std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    {
      Helper helper(&card, library, Cell{.name = "removed"});
      helper.WaitMade();
      for (int index = 0; index < 20; ++index) helper.Step();
      helper.Drain();
      shown += (helper.ran.shown != 0 ? 1 : 0);
      // A create that has not begun, a destroy whose fence never comes and a first frame that never ends.
      ComPtr<ID3D12Fence> never;
      card.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(never.GetAddressOf()));
      library->FirstFrame(card.device, never, 5);
      library->Destroy(library->Create(card.device, {64, 64}, RRG_SIGNAL_INDIRECT_DIFFUSE, 0), {}, card.device, never, 5);
      library->Create(card.device, {65, 64}, RRG_SIGNAL_INDIRECT_DIFFUSE, 0);
      helper.context->Release();
      if (!library->DropDevice(card.device.Get())) return 3;
    }
    mock.forget();
    mock.state->fence = nullptr;
    if (mock.state->made != mock.state->destroyed) return 4;
    if ((word & static_cast<LONG>(RRG_OK_INSIDE)) != 0) return 5;
    ID3D12Device* device = card.device.Detach();
    ComPtr<IDXGIAdapter1> adapter = card.adapter;
    card = {};
    const ULONG left = device->Release();
    std::printf("device references left: %lu\n", left);
    if (left != 0) return 6;
  }
  std::printf("shown in %u of 2 lives\n", shown);
  return (shown == 2 ? 0 : 7);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) return 2;
  const std::wstring mode = argv[1];
  folder = std::filesystem::absolute((mode == L"child" || mode == L"removed") ? argv[2] : argv[1]);
  if (mode == L"child") return Child(argc, argv);
  if (mode == L"removed") return Removed();
  std::signal(SIGABRT, Aborted);
  std::vector<std::wstring> names;
  for (int index = 2; index < argc; ++index) names.emplace_back(argv[index]);
  const auto wanted = [&](const wchar_t* name) { return names.empty() || std::ranges::find(names, name) != names.end(); };
  const auto timed = [&](const wchar_t* name, const std::function<void()>& run) {
    if (!wanted(name)) return;
    const auto started = std::chrono::steady_clock::now();
    run();
    std::printf("-- %ls: %.1f s\n", name, std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
  };
  timed(L"place", PlaceCells);
  timed(L"recorded", RecordedCells);
  timed(L"marker", [] { MarkerCells(folder); });
  if (wanted(L"words") || wanted(L"planted") || wanted(L"errors") || wanted(L"pictures") || wanted(L"library") || wanted(L"host")) {
    auto* card = new Card;  // the libraries' threads outlive main
    if (!passes.Load() || !mock.Load(folder) || !card->Create(true)) {
      std::printf("FAIL the card, the mock or the passes\n");
      return 1;
    }
    rrg_test_hooks = Hooks();
    timed(L"words", [&] { WordCells(card); });
    timed(L"planted", [&] { PlantedCells(card); });
    timed(L"errors", [&] { ErrorCells(card); });
    timed(L"pictures", [&] { PictureCells(card); });
    timed(L"library", [&] { LibraryCells(card); });
    timed(L"host", [&] { HostCells(card); });
  }
  timed(L"children", ChildCells);
  std::printf("%s: %d failed%s\n", (failures == 0 ? "ALL PASS" : "FAILED"), failures, skipped.c_str());
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), (failures == 0 ? 0 : 1));  // the libraries' threads are not joined
  return 1;
}
