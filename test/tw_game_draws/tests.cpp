/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The add-on's motion against the true move of every vertex, in the game's own recorded frames: two "draws" frames of the
// pass dump in a row (pass_dump.hpp, "2 <label> draws"; test\tw_d3d11_replay\replay_draws.hpp reads them) hold every buffer,
// texture and constant each game draw read. Each draw that wrote the scene's depth runs its OWN vertex shader (hull, domain
// and geometry shaders too) again in both frames with its places written out (stream output), an instance of the second frame
// is found in the first by its places alone, and the second frame's triangles are drawn with both: per pixel, where the game
// itself had that point of the surface a frame earlier. No motion shader of the add-on takes part in the truth.
//   game_draws.exe --self-test <source folder> <twattila folder> <work folder>
//   game_draws.exe --crowds                     the self test's part that needs no card (plants.hpp)
//   game_draws.exe --judge <frame N> <frame N + 1> <source folder> <twattila folder> [--motion <file>] [--allow <hash,...>]
//                  [--truth <file>] [--speed <m/s>]
// Exit 0: every bar holds; 1: a bar fails, or the frames can't be judged; 2: the arguments, the files' form, the device or the memory.
// The motion under test: what the upscaler got (the second frame's event "aa.motion", anti_aliasing.hpp: every pixel's, the sky's
// too; object_motion.hpp's targets beside it say, read by motion.hlsli's ObjectMotionAt, where it is a thing's own); in older dumps
// the event "ao.draw"'s targets (the camera's where they have none); or --motion: a finished one, two floats a pixel in render pixels, x
// right, y down, to where the pixel was (new motion code run anywhere). --truth: the truth written out, four floats a pixel
// (the motion, w then less w now, 2 sure / 1 not / 0 nothing). --allow: vertex shaders known to have no motion yet: G3 names
// them and goes on.
// The bars, written before any run of the game's frames. A pixel is right within 0.1 px or, where that is more, the float32
// floor of the game's own places (8 x 2^-24 x (the eye's largest coordinate + w) metres there) + one step of the motion in 16-bit
// floats (NVIDIA takes RG16_FLOAT as well as RG32_FLOAT: DLSS guide 3.6.1; 0.125 px from 128 px on). Per vertex shader:
//   G1  where the add-on says it knows the motion (1,000 pixels or more): >= 99.9 % right.
//   G2  surfaces that stand (their motion is the camera's within that; 1,000 or more): >= 99.9 % right. With an older dump the
//       pixels nothing is written at get this test's own camera motion: only a finished motion ("aa.motion", --motion) shows the add-on's, and
//       there the sky too, as far away as can be. A camera that hardly moved (printed) can't show a wrong last camera; one that did not
//       move at all: the mean motion of what stands at most 0.01 px, x and y, and how much of it is exactly 0 is printed (DLSS guide 8.4.1).
//   G3  surfaces that move on their own (500 or more): >= 95 % right; else the shader is named. A finished motion without words: at most
//       0.1 % of them further off than with nothing written.
//   G4  every surface is judged or named, else there is no verdict: the truth covers >= 90 % of the pixels with a depth and of
//       each vertex shader's own (one with over 10 % and 500 of them or more not judged is named, --allow lets it go), at most 1 % of
//       the pixels are no draw's, every draw of the scene's depth could be run (else its shader is named, --allow the same),
//       no draw has more triangles than the game counted, and 500 pixels or more move.
//   G5  the motion's length over the right pixels of a shader (500 or more, 0.05 px or more on average): the true one's within 1 %.
//   What the shaders below those numbers have is added up and judged as one (G4: 0.1 % of the pixels).
// A pixel has no truth where its instance is not sure, where two surfaces with other motions lie in one place, or where no
// recorded draw has its depth. An instance is sure when one of its equals alone was within --speed (12 m/s by default) x the
// time + 0.02 m; or when its draw kept its order: 8 instances or more, as many in both frames, each one's own number within
// that way and, for this one, no equal nearer (grass, stakes); never where another one now stands nearer to that earlier place; or when the shapes tell (a man's pose). It is not when most of
// its mesh found nobody: faster than --speed (a volley). Over 0.5 m between the frames (12 m/s: 0.04 s) nobody can say who
// was who, and the add-on's own search errs alike (motion.hlsli PLACEMENT_REACH, "soldiers stand further apart"): such a pair
// is refused. Campaign map: --speed 0.48 (0.04 units a metre: Host::campaign_metre), 12 for its men (Host::campaign_figure_metre: life size).
// The self test: a small "game" recorded by the dump's own code (men who walk and bend, in another order each frame; standing
// and sliding things; a strip; holes; equal tufts of grass in one order; equal posts closer than a step in another each frame), its own motion pass knowing who was who, the add-on's own aa_dlaa_prepare behind it: PASS wanted, the truth
// within 0.02 px of it; its viewport is a part of its targets, as at a DLSS render scale. CONTROLS, each must fail its bar: the posts not
// allowed (G4, them alone), the grass in another order (G4), the reviewers' (plants.hpp), the camera's motion alone (G3), the motion turned round (G1), the
// neighbour's earlier place (G1), one shader's motion left out (G3, that one named), another earlier camera (G1), a finished
// motion from a camera that stood still (G2), what the upscaler got with one fault each (plants.hpp HandedOver, StillCamera), the same frame given twice (G1), a draw's instances from the draw before it
// (G4), a frame whose draws are half lost (G4).
#define main replay_main
#include "test/tw_d3d11_replay/replay.cpp"
#undef main

#include <DirectXMath.h>
#include <bit>
#include <cfloat>
#include <set>
#include <span>

#include "test/no_dialogs.hpp"

namespace judge {

using Float4 = DirectX::XMFLOAT4;
using Double3 = std::array<double, 3>;

constexpr double PIXEL_BAR = 0.1;
constexpr double FLOOR_STEPS = 8.0 / 16777216.0;
constexpr size_t SAMPLES = 8;  // places an instance is found by
constexpr UINT CHUNK_BYTES = 256u << 20;
constexpr double MOST_REACH = 0.5;  // metres a thing may move between the frames (motion.hlsli PLACEMENT_REACH)
constexpr size_t LEAST_ORDERED = 8;  // instances whose order says something
static size_t batch_places = size_t{1} << 25;  // a typed view holds 2^27; a battle's frame has 200 million (66 million triangles)
constexpr size_t MOST_NEAR = 32;                  // equals within reach: more are not told apart, and looking at all of them takes hours

static fs::path source_folder;
static fs::path twattila_folder;
static double most_speed = 12.0;
static bool still_camera = false;  // the self test's: its camera stands, but for the jitter

struct Camera {
  std::array<float, 120> c = {};
  bool valid = false;

  [[nodiscard]] double Row(size_t row, size_t column) const { return double(c[((9 + row) * 4) + column]); }
  // The row's last term with places taken from the eye.
  [[nodiscard]] double AtEye(size_t row) const {
    return (Row(row, 0) * double(c[0])) + (Row(row, 1) * double(c[1])) + (Row(row, 2) * double(c[2])) + Row(row, 3);
  }
  [[nodiscard]] double Dot(size_t a, size_t b) const { return (Row(a, 0) * Row(b, 0)) + (Row(a, 1) * Row(b, 1)) + (Row(a, 2) * Row(b, 2)); }
  [[nodiscard]] double Jitter(size_t axis) const { return Dot(axis, 3) / Dot(3, 3); }
  // The place from the eye that has this clip x, y and w.
  [[nodiscard]] Double3 FromClip(double x, double y, double w) const {
    const std::array<double, 3> right = {x - AtEye(0), y - AtEye(1), w - AtEye(3)};
    constexpr std::array<size_t, 3> ROWS = {0, 1, 3};
    const auto determinant = [](const std::array<std::array<double, 3>, 3>& m) {
      return (m[0][0] * ((m[1][1] * m[2][2]) - (m[1][2] * m[2][1]))) - (m[0][1] * ((m[1][0] * m[2][2]) - (m[1][2] * m[2][0])))
             + (m[0][2] * ((m[1][0] * m[2][1]) - (m[1][1] * m[2][0])));
    };
    std::array<std::array<double, 3>, 3> m = {};
    for (size_t row = 0; row < 3; ++row) {
      for (size_t column = 0; column < 3; ++column) m[row][column] = Row(ROWS[row], column);
    }
    const double whole = determinant(m);
    Double3 place = {};
    for (size_t column = 0; column < 3; ++column) {
      auto with = m;
      for (size_t row = 0; row < 3; ++row) with[row][column] = right[row];
      place[column] = determinant(with) / whole;
    }
    return place;
  }
};

struct Draw {
  int event = 0;
  uint32_t shader = 0;
  std::string key;  // the mesh and how it is drawn: the same in both frames
  size_t first = 0;  // of its places
  size_t vertices = 0;
  size_t instances = 0;
  std::array<float, 6> viewport = {};
  json raster;
};

struct Shot {
  std::vector<Draw> draws;
  std::vector<Float4> clip;
  Camera camera;
  size_t other_cameras = 0;
  size_t left_out = 0;      // draws of the scene's depth that could not be run
  size_t counts_apart = 0;  // with more triangles than the game counted
  size_t drawn_again = 0;   // with fewer: the add-on drew them again
  std::map<std::string, size_t> why;
  std::set<uint32_t> not_run;  // the left out draws' vertex shaders (0: not in the dump)
  UINT width = 0;
  UINT height = 0;
  std::vector<float> depth;
};

struct Given {
  std::vector<Float4> motion;  // xy, z the word
  bool finished = false;       // its pixels without a word are final too
};

static ComPtr<ID3DBlob> CompileFile(const fs::path& file, const char* entry, const char* target, const std::vector<D3D_SHADER_MACRO>& defines,
                                    const fs::path& include) {
  // The kernel's own include is of the tree under test, not of this folder.
  struct Includes : ID3DInclude {
    fs::path folder;
    std::vector<uint8_t> data;
    HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID /*parent*/, LPCVOID* out, UINT* bytes) noexcept override {
      data = ReadFile(folder / name);
      if (data.empty()) return E_FAIL;
      *out = data.data();
      *bytes = static_cast<UINT>(data.size());
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Close(LPCVOID /*data*/) noexcept override { return S_OK; }
  } includes;
  includes.folder = include;
  auto macros = defines;
  macros.push_back({});
  const auto text = ReadFile(file);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), file.filename().string().c_str(), macros.data(), &includes, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s %s: %s\n", file.string().c_str(), entry, (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?"));
    std::exit(2);
  }
  return code;
}

static bool WritesDepth(const json& host) {
  const json& words = host["om"]["depth_stencil"];
  if (words.is_null()) return true;
  D3D11_DEPTH_STENCIL_DESC desc = {};
  const auto raw = words.get<std::vector<uint32_t>>();
  if (raw.size() * 4 != sizeof(desc)) return false;
  std::memcpy(&desc, raw.data(), sizeof(desc));
  return desc.DepthEnable != FALSE && desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
}

static bool FillCopy(const Frame& frame, Copy* copy) {
  return std::ranges::all_of(copy->subresources, [&](auto& subresource) { return !subresource.data.empty() || ReadBlob(frame.folder, &subresource); });
}

// The scene's depth: the depth most draws with three targets or more (the G-buffer's) are drawn with.
static std::string SceneDepth(const Frame& frame) {
  std::map<std::string, size_t> draws;
  for (const auto& event : frame.manifest["events"]) {
    if (event["name"] != "draw" || event["host"]["om"]["dsv"].is_null() || event["host"]["om"]["rtv"].size() < 3) continue;
    ++draws[frame.copies[event["host"]["om"]["dsv"][0].get<size_t>()].id];
  }
  const auto most = std::ranges::max_element(draws, {}, [](const auto& entry) { return entry.second; });
  return (most == draws.end()) ? std::string() : most->first;
}

// The event that holds the motion under test: the upscaler's own, else the ambient light's (none: the frame's end).
static const json* MotionEvent(const Frame& frame) {
  const json* ambient = nullptr;
  for (const auto& event : frame.manifest["events"]) {
    if (event["before"].contains("aa.motion")) return &event;
    if (ambient == nullptr && (event["before"].contains("ao.drawn_depth") || event["before"].contains("ao.redrawn"))) ambient = &event;
  }
  return ambient;
}

// A frame's draws of the scene's depth up to its motion's event (else all), their places and the depth they left.
static bool Take(Frame* frame, Shot* shot) {
  const std::string depth_id = SceneDepth(*frame);
  if (depth_id.empty()) {
    std::printf("%s: no draw with three targets and a depth\n", frame->folder.string().c_str());
    return false;
  }
  const json* const motion_event = MotionEvent(*frame);
  const int end = (motion_event == nullptr) ? INT_MAX : (*motion_event)["index"].get<int>();
  std::map<int, std::vector<uint64_t>> statistics;
  for (const auto& row : frame->manifest["stats"]) {
    auto& counts = statistics[row[0].get<int>()];
    for (size_t index = 1; index < row.size(); ++index) counts.push_back(row[index].is_null() ? UINT64_MAX : row[index].get<uint64_t>());
  }
  struct Live {
    ComPtr<ID3D11Resource> resource;
    size_t holds = SIZE_MAX;
  };
  std::map<std::string, Live> live;
  std::map<std::string, size_t> latest;  // by native id: its last copy so far
  const auto of_frame = [&](const Copy& named) -> ID3D11Resource* {
    const auto found = latest.find(named.id);
    const size_t index = (found == latest.end()) ? static_cast<size_t>(&named - frame->copies.data()) : found->second;
    Live& own = live[named.id];
    if (own.holds == index) return own.resource.Get();
    Copy copy = frame->copies[index];
    if (copy.multisampled || !FillCopy(*frame, &copy)) return nullptr;
    if (!own.resource) {
      own.resource = Make(copy);
    } else {
      Upload(own.resource.Get(), copy);
    }
    own.holds = index;
    return own.resource.Get();
  };
  std::map<int, uint32_t> hashes;  // by the shader's copy
  // The game's own name where the recorder has it (the code bound may be the add-on's).
  const auto hash_of = [&](const json& event) -> uint32_t {
    if (const auto named = static_cast<uint32_t>(std::stoul(event["values"].value("vs", std::string("0")), nullptr, 16)); named != 0) return named;
    const int shader = event["host"]["vs"]["shader"];
    if (shader < 0) return 0;
    if (!hashes.contains(shader)) {
      const auto& code = frame->copies[static_cast<size_t>(shader)].subresources[0].data;
      hashes[shader] = renodx::utils::hash::ComputeCRC32(code.data(), code.size());
    }
    return hashes[shader];
  };
  const json* this_event = nullptr;
  const auto leave_out = [&](const std::string& why) {
    ++shot->left_out;
    ++shot->why[std::format("{}, vertex shader {:08X}", why, hash_of(*this_event))];
    shot->not_run.insert(hash_of(*this_event));
  };
  // Places leave the card in chunks.
  ComPtr<ID3D11Buffer> chunk;
  UINT chunk_size = 0;
  UINT chunk_used = 0;
  const auto empty_chunk = [&] {
    if (chunk_used == 0) return;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = chunk_used, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()); FAILED(result)) GpuStop("the places' staging buffer", result);
    const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = chunk_used, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, chunk.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (const HRESULT result = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped); FAILED(result)) GpuStop("the places' readback", result);
    const auto* places = static_cast<const Float4*>(mapped.pData);
    shot->clip.insert(shot->clip.end(), places, places + (chunk_used / sizeof(Float4)));
    context->Unmap(staging.Get(), 0);
    chunk_used = 0;
    if (const double now = tw_test::PrivateGb(false); now > tw_test::MaxPrivateGb()) {
      std::printf("stopped: %.1f GB of private memory (at most %.0f: RENODX_TW_TEST_MAX_PRIVATE_GB)\n", now, tw_test::MaxPrivateGb());
      std::exit(2);
    }
  };
  size_t most_places = 0;
  for (const auto& event : frame->manifest["events"]) {
    const int index = event["index"];
    if (index >= end) break;
    if (event["name"] != "draw" || event["host"]["om"]["dsv"].is_null() || frame->copies[event["host"]["om"]["dsv"][0].get<size_t>()].id != depth_id) continue;
    if (const auto found = statistics.find(index); found != statistics.end() && found->second.size() == 11 && found->second[5] != UINT64_MAX) most_places += found->second[5] * 3;
  }
  shot->clip.reserve(most_places);
  constexpr D3D11_QUERY_DESC WRITTEN = {.Query = D3D11_QUERY_SO_STATISTICS};
  ComPtr<ID3D11Query> query;
  device->CreateQuery(&WRITTEN, query.GetAddressOf());
  std::map<int, ComPtr<ID3D11GeometryShader>> outputs;
  std::map<std::array<float, 20>, std::pair<size_t, Camera>> cameras;
  size_t taken = 0;
  size_t last_owner_copies = 0;
  for (const auto& event : frame->manifest["events"]) {
    for (const size_t copies = event["copies"]; taken < copies; ++taken) latest[frame->copies[taken].id] = taken;
    const int index = event["index"];
    if (index >= end) break;
    const json& game = event["host"];
    if (event["name"] != "draw" || game["om"]["dsv"].is_null() || frame->copies[game["om"]["dsv"][0].get<size_t>()].id != depth_id || !WritesDepth(game)) continue;
    this_event = &event;
    const auto found = statistics.find(index);
    if (found == statistics.end() || found->second.size() != 11 || found->second[5] == UINT64_MAX) {
      leave_out("no recorded counts");
      continue;
    }
    if (found->second[5] == 0) continue;  // no triangle of it: skipped by the add-on, or empty
    last_owner_copies = taken;
    const std::array<int, 3> stages = {game["gs"]["shader"], game["ds"]["shader"], game["vs"]["shader"]};
    if (stages[2] < 0) {
      leave_out("its vertex shader is not in the dump");
      continue;
    }
    const auto topology = static_cast<D3D11_PRIMITIVE_TOPOLOGY>(game["ia"]["topology"].get<int>());
    if (stages[0] < 0 && stages[1] < 0 && topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST && topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP) {
      leave_out("lines or points");
      continue;
    }
    json own = event;
    json& host = own["host"];
    const json nothing = {{"shader", -1}, {"srv", json::array()}, {"cb", json::array()}, {"sampler", json::array()}, {"uav", json::array()}};
    host["ps"] = nothing;
    host["cs"] = nothing;
    host["om"]["rtv"] = json::array();
    host["om"]["uav"] = json::array();
    host["om"]["dsv"] = nullptr;
    host["om"]["blend"] = nullptr;
    host["om"]["depth_stencil"] = nullptr;
    HostResources unused;
    if (const auto why = BindHost(*frame, own, &unused, of_frame); !why.empty()) {
      leave_out(why);
      continue;
    }
    const int last_stage = (stages[0] >= 0) ? stages[0] : ((stages[1] >= 0) ? stages[1] : stages[2]);
    auto& output = outputs[last_stage];
    if (!output) {
      const auto& code = frame->copies[static_cast<size_t>(last_stage)].subresources[0].data;
      constexpr D3D11_SO_DECLARATION_ENTRY PLACE = {.SemanticName = "SV_Position", .ComponentCount = 4};
      constexpr UINT STRIDE = sizeof(Float4);
      if (FAILED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &PLACE, 1, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                             output.GetAddressOf()))) {
        leave_out("no stream output of its shader");
        continue;
      }
    }
    uint64_t triangles = found->second[5];
    if (triangles * 3 * sizeof(Float4) > UINT_MAX / 2) {
      leave_out("too many triangles");
      continue;
    }
    const UINT bytes = static_cast<UINT>(triangles * 3 * sizeof(Float4));
    if (chunk_used + bytes > chunk_size) {
      empty_chunk();
      if (bytes > chunk_size) {
        chunk_size = std::max(bytes, CHUNK_BYTES);
        const D3D11_BUFFER_DESC desc = {.ByteWidth = chunk_size, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
        if (const HRESULT result = device->CreateBuffer(&desc, nullptr, chunk.ReleaseAndGetAddressOf()); FAILED(result)) GpuStop("the places' buffer", result);
      }
    }
    context->GSSetShader(output.Get(), nullptr, 0);
    context->SOSetTargets(1, chunk.GetAddressOf(), &chunk_used);
    const json& draw = game["draw"];
    const std::string kind = draw["kind"];
    size_t instances = 1;
    std::string counts;
    context->Begin(query.Get());
    if (kind == "draw") {
      instances = draw["instance_count"];
      counts = std::format("{} {}", draw["vertex_count"].get<UINT>(), draw["first_vertex"].get<UINT>());
      context->DrawInstanced(draw["vertex_count"], draw["instance_count"], draw["first_vertex"], draw["first_instance"]);
    } else if (kind == "indexed") {
      instances = draw["instance_count"];
      counts = std::format("{} {} {}", draw["index_count"].get<UINT>(), draw["first_index"].get<UINT>(), draw["vertex_offset"].get<int>());
      context->DrawIndexedInstanced(draw["index_count"], draw["instance_count"], draw["first_index"], draw["vertex_offset"], draw["first_instance"]);
    }
    context->End(query.Get());
    ID3D11Buffer* const no_buffer = nullptr;
    context->SOSetTargets(1, &no_buffer, &chunk_used);
    D3D11_QUERY_DATA_SO_STATISTICS written = {};
    WaitIdle("a draw's places");  // stops the run by itself: 30 s, or a lost device
    if (const HRESULT result = context->GetData(query.Get(), &written, sizeof(written), 0); result != S_OK) GpuStop("the places' counts", result);
    if (counts.empty()) {
      leave_out("an indirect draw");
      continue;
    }
    // More than the game's own draw had: the add-on drew it again before the next event (the counts go up to there).
    if (written.PrimitivesStorageNeeded > triangles) {
      ++shot->counts_apart;
      leave_out("more triangles than the game counted");
      continue;
    }
    shot->drawn_again += (written.PrimitivesStorageNeeded < triangles) ? 1 : 0;
    triangles = written.PrimitivesStorageNeeded;
    if (triangles == 0) {
      leave_out("no triangle came out of its shaders");
      continue;
    }
    const size_t vertices = static_cast<size_t>(triangles * 3);
    if (instances == 0 || vertices % instances != 0) {
      leave_out("its instances have other counts each");
      continue;
    }
    Draw made = {.event = index, .shader = hash_of(event), .first = shot->clip.size() + (chunk_used / sizeof(Float4)), .vertices = vertices / instances,
                 .instances = instances, .raster = game["rs"]["state"]};
    made.key = std::format("{:08X} {} {}", made.shader, static_cast<int>(topology), counts);
    if (!game["ia"]["ib"].is_null()) {
      made.key += std::format(" ib {} {}", frame->copies[game["ia"]["ib"][0].get<size_t>()].id, game["ia"]["ib"][2].get<UINT>());
    }
    for (const auto& buffer : game["ia"]["vb"]) {
      if (buffer[0].get<UINT>() != 0) continue;
      const size_t named = buffer[1];
      made.key += std::format(" vb {} {}", frame->copies[named].id, buffer[3].get<UINT>());
      // The battle sea's grid goes with the camera (motion_sea.hlsli): with its middle at another resting place (POSITION1's x and z of its
      // first vertex, not the same bits) a vertex number is other water, so it has no earlier self here and G4 names it: no verdict.
      if (made.shader != 0xAB20418F && made.shader != 0xF80C6EEE) continue;
      const auto last = latest.find(frame->copies[named].id);
      Copy sea = frame->copies[last == latest.end() ? named : last->second];
      std::array<uint32_t, 3> rest = {};
      const size_t at = size_t{buffer[3].get<UINT>()} + 12;
      if (FillCopy(*frame, &sea) && sea.subresources[0].data.size() >= at + sizeof(rest)) std::memcpy(rest.data(), sea.subresources[0].data.data() + at, sizeof(rest));
      made.key += std::format(" rest {:08X} {:08X}", rest[0], rest[2]);
    }
    if (!game["rs"]["viewports"].empty()) made.viewport = game["rs"]["viewports"][0].get<std::array<float, 6>>();
    shot->draws.push_back(std::move(made));
    chunk_used += static_cast<UINT>(vertices * sizeof(Float4));
    // The camera most of them read.
    for (const auto& constants : game["vs"]["cb"]) {
      if (constants[0].get<UINT>() != 0) continue;
      const Copy& named = frame->copies[constants[1].get<size_t>()];
      Copy copy = frame->copies[latest.contains(named.id) ? latest[named.id] : constants[1].get<size_t>()];
      const size_t from = constants[2].get<size_t>() * 16;
      Camera camera;
      if (!FillCopy(*frame, &copy) || copy.subresources[0].data.size() < from + sizeof(camera.c)) break;
      std::memcpy(camera.c.data(), copy.subresources[0].data.data() + from, sizeof(camera.c));
      camera.valid = camera.c[32] == 0.f && camera.c[33] == 0.f && camera.c[34] == 1.f && camera.c[35] == 0.f;
      if (!camera.valid) break;
      std::array<float, 20> name = {};
      std::copy_n(camera.c.begin(), 4, name.begin());
      std::copy_n(camera.c.begin() + 36, 16, name.begin() + 4);
      auto& votes = cameras[name];
      ++votes.first;
      votes.second = camera;
      break;
    }
  }
  empty_chunk();
  context->ClearState();
  size_t most = 0;
  for (const auto& [name, votes] : cameras) {
    shot->other_cameras += votes.first;
    if (votes.first > most) {
      most = votes.first;
      shot->camera = votes.second;
    }
  }
  shot->other_cameras -= most;
  // The depth they left: its first copy after the last of them, else the frame's end.
  size_t depth_copy = SIZE_MAX;
  for (size_t index = last_owner_copies; index < frame->copies.size() && depth_copy == SIZE_MAX; ++index) {
    if (frame->copies[index].id == depth_id) {
      depth_copy = index;
    }
  }
  if (motion_event != nullptr && depth_copy != SIZE_MAX && depth_copy >= (*motion_event)["copies"].get<size_t>()) {
    const auto writes = std::ranges::count_if(frame->manifest["events"], [&](const json& event) {
      const json& om = event["host"]["om"];
      return event["index"].get<int>() > end && event["name"] == "draw" && !om["dsv"].is_null() && frame->copies[om["dsv"][0].get<size_t>()].id == depth_id && WritesDepth(event["host"]);
    });
    std::printf("%s: the scene's depth was copied after the motion under test (\"%s\"), %d draws wrote into it in between: where they did, pixels are nobody's\n",
                frame->folder.string().c_str(), frame->copies[depth_copy].reason.c_str(), static_cast<int>(writes));
  }
  if (depth_copy == SIZE_MAX || !shot->camera.valid || shot->draws.empty()) {
    std::printf("%s: %s\n", frame->folder.string().c_str(),
                (depth_copy == SIZE_MAX ? "no copy of the scene's depth after its draws" : (shot->draws.empty() ? "no draw of it could be run" : "no camera at the vertex shaders' b0")));
    return false;
  }
  Copy depth = frame->copies[depth_copy];
  if (depth.multisampled || !FillCopy(*frame, &depth)) {
    std::printf("%s: the scene's depth is %s\n", frame->folder.string().c_str(), (depth.multisampled ? "multisampled (not in the dump): MSAA off" : "not readable"));
    return false;
  }
  const auto& level = depth.subresources[0];
  // The game's targets keep the display's size at a DLSS render scale: the picture is the viewport most draws have.
  std::map<std::array<float, 6>, size_t> viewports;
  for (const Draw& draw : shot->draws) ++viewports[draw.viewport];
  const std::array<float, 6> picture = std::ranges::max_element(viewports, {}, [](const auto& entry) { return entry.second; })->first;
  shot->width = static_cast<UINT>(picture[2]);
  shot->height = static_cast<UINT>(picture[3]);
  if (picture[0] != 0.f || picture[1] != 0.f || shot->width == 0 || shot->height == 0 || shot->width > level.width || shot->height > level.height) {
    std::printf("%s: most draws' viewport (%.1f x %.1f at %.1f, %.1f) is not a part of the depth's %u x %u from its corner\n", frame->folder.string().c_str(), picture[2], picture[3],
                picture[0], picture[1], level.width, level.height);
    return false;
  }
  std::erase_if(shot->draws, [&](const Draw& draw) {
    if (draw.viewport == picture) return false;
    ++shot->left_out;
    ++shot->why[std::format("another viewport, vertex shader {:08X}", draw.shader)];
    shot->not_run.insert(draw.shader);
    return true;
  });
  shot->depth.resize(size_t{shot->width} * shot->height);
  const int format = depth.desc["Format"];
  const bool bits24 = format >= DXGI_FORMAT_R24G8_TYPELESS && format <= DXGI_FORMAT_X24_TYPELESS_G8_UINT;
  const size_t step = (format >= DXGI_FORMAT_R32G8X24_TYPELESS && format <= DXGI_FORMAT_X32_TYPELESS_G8X24_UINT) ? 8 : 4;
  for (UINT y = 0; y < shot->height; ++y) {
    for (UINT x = 0; x < shot->width; ++x) {
      uint32_t word = 0;
      std::memcpy(&word, level.data.data() + (size_t{y} * level.row_bytes) + (x * step), 4);
      shot->depth[(size_t{y} * shot->width) + x] = bits24 ? static_cast<float>(double(word & 0xFFFFFFu) / 16777215.0) : std::bit_cast<float>(word);
    }
  }
  return true;
}

struct Instance {
  size_t draw = 0;
  size_t first = 0;  // of its places
  std::array<Double3, SAMPLES> places = {};
  Double3 middle = {};
};

// A thing's way between the frames at most; none where their times don't say or nobody could be told apart.
static std::optional<double> Reach(const Shot& a, const Shot& b) {
  const double step = double(b.camera.c[26 * 4]) - double(a.camera.c[26 * 4]);
  const double reach = (most_speed * step) + 0.02;
  if (step >= 0.0 && reach <= MOST_REACH) return reach;
  std::printf("the time between the frames is %.4f s: a thing at %.1f m/s moves %.2f m, over %.1f m nobody can say who was who: no verdict\n", step, most_speed, reach, MOST_REACH);
  return std::nullopt;
}

struct Pairs {
  std::vector<Float4> before;    // the second frame's vertices a frame earlier
  std::vector<uint32_t> words;   // its instances: 2 sure, 1 not
  std::vector<uint32_t> shaders;
  std::vector<size_t> draw_rows;  // each draw's first instance
  size_t sure = 0;
  size_t ordered = 0;  // of them by their draw's own order
  size_t alone = 0;    // none of its equals within reach
  size_t several = 0;  // more than one, and their shapes don't tell
};
static bool ask_neighbours = true;  // Pair's nobody_nearer; off: the self test's control

// The second frame's instances found in the first one by their places alone.
static Pairs Pair(const Shot& a, const Shot& b, double reach) {
  using Key = std::pair<std::string, size_t>;
  const auto list = [](const Shot& shot, std::map<Key, std::vector<Instance>>* instances) {
    for (size_t draw = 0; draw < shot.draws.size(); ++draw) {
      const Draw& of = shot.draws[draw];
      auto& same = (*instances)[{of.key, of.vertices}];
      for (size_t number = 0; number < of.instances; ++number) {
        Instance instance = {.draw = draw, .first = of.first + (number * of.vertices)};
        for (size_t sample = 0; sample < SAMPLES; ++sample) {
          const Float4& clip = shot.clip[instance.first + (sample * (of.vertices - 1) / (SAMPLES - 1))];
          instance.places[sample] = shot.camera.FromClip(clip.x, clip.y, clip.w);
          for (size_t axis = 0; axis < 3; ++axis) {
            instance.places[sample][axis] += double(shot.camera.c[axis]);
            instance.middle[axis] += instance.places[sample][axis] / double(SAMPLES);
          }
        }
        same.push_back(instance);
      }
    }
  };
  std::map<Key, std::vector<Instance>> first;
  std::map<Key, std::vector<Instance>> second;
  list(a, &first);
  list(b, &second);
  Pairs pairs = {.before = b.clip};
  for (const Draw& draw : b.draws) {
    pairs.draw_rows.push_back(pairs.words.size());
    pairs.words.insert(pairs.words.end(), draw.instances, 1u);
    pairs.shaders.insert(pairs.shaders.end(), draw.instances, draw.shader);
  }
  // Apart: as whole things, and as shapes with their middles on each other.
  const auto apart = [](const Instance& x, const Instance& y, bool shape) {
    double sum = 0.0;
    for (size_t sample = 0; sample < SAMPLES; ++sample) {
      for (size_t axis = 0; axis < 3; ++axis) {
        const double distance = (x.places[sample][axis] - y.places[sample][axis]) - (shape ? x.middle[axis] - y.middle[axis] : 0.0);
        sum += distance * distance;
      }
    }
    return std::sqrt(sum / double(SAMPLES));
  };
  using Cell = std::array<int64_t, 3>;
  const auto cell_of = [reach](const Double3& place) {
    Cell cell = {};
    for (size_t axis = 0; axis < 3; ++axis) cell[axis] = static_cast<int64_t>(std::floor(place[axis] / reach));
    return cell;
  };
  for (const auto& [key, wanted] : second) {
    const auto found = first.find(key);
    std::map<Cell, std::vector<size_t>> cells;
    if (found != first.end()) {
      for (size_t index = 0; index < found->second.size(); ++index) {
        const Double3& middle = found->second[index].middle;
        if (std::ranges::all_of(middle, [](double value) { return std::isfinite(value); })) cells[cell_of(middle)].push_back(index);
      }
    }
    std::map<Cell, std::vector<size_t>> now_cells;
    for (size_t index = 0; index < wanted.size(); ++index) {
      if (std::ranges::all_of(wanted[index].middle, [](double value) { return std::isfinite(value); })) now_cells[cell_of(wanted[index].middle)].push_back(index);
    }
    // Nobody else now stands nearer to where the one before stood (what came into the picture is not its neighbour).
    const auto nobody_nearer = [&](size_t earlier, size_t now) {
      if (!ask_neighbours) return true;
      const double way = apart(wanted[now], found->second[earlier], false);
      const Cell cell = cell_of(found->second[earlier].middle);
      for (int64_t neighbour = 0; neighbour < 27; ++neighbour) {
        const auto there = now_cells.find({cell[0] + (neighbour % 3) - 1, cell[1] + (neighbour / 3 % 3) - 1, cell[2] + (neighbour / 9) - 1});
        if (there == now_cells.end()) continue;
        if (std::ranges::any_of(there->second, [&](size_t other) { return other != now && apart(wanted[other], found->second[earlier], false) < way - 1e-4; })) return false;
      }
      return true;
    };
    std::vector<std::pair<size_t, size_t>> chosen;  // of the first frame, of the second
    const size_t alone_before = pairs.alone;
    // Each draw's earlier self where every one of its instances is within reach of the same number's (SIZE_MAX: none).
    std::map<size_t, size_t> earlier_draws;  // by its draw: the first instance's place in the first frame's list
    std::map<size_t, size_t> own_first;      //   and in this one
    for (size_t index = 0; index < wanted.size(); ++index) {
      const size_t draw = wanted[index].draw;
      const size_t count = b.draws[draw].instances;
      if (!own_first.try_emplace(draw, index).second) continue;
      earlier_draws[draw] = SIZE_MAX;
      if (count < LEAST_ORDERED || found == first.end()) continue;
      const auto& all = found->second;
      for (size_t other = 0; other < all.size() && earlier_draws[draw] == SIZE_MAX; other += a.draws[all[other].draw].instances) {
        if (a.draws[all[other].draw].instances != count) continue;
        size_t number = 0;
        while (number < count && apart(wanted[index + number], all[other + number], false) <= reach) ++number;
        if (number == count) earlier_draws[draw] = other;
      }
    }
    for (size_t index = 0; index < wanted.size(); ++index) {
      const Instance& instance = wanted[index];
      if (!std::ranges::all_of(instance.middle, [](double value) { return std::isfinite(value); })) {
        ++pairs.alone;  // a place that is no number is nobody's
        continue;
      }
      std::vector<size_t> near_ones;
      const Cell cell = cell_of(instance.middle);
      if (const size_t earlier = earlier_draws[instance.draw]; earlier != SIZE_MAX) {
        const size_t same_number = earlier + (index - own_first[instance.draw]);
        const double way = apart(instance, found->second[same_number], false);
        bool nearest = true;
        for (int64_t neighbour = 0; neighbour < 27 && nearest; ++neighbour) {
          const auto there = cells.find({cell[0] + (neighbour % 3) - 1, cell[1] + (neighbour / 3 % 3) - 1, cell[2] + (neighbour / 9) - 1});
          nearest = there == cells.end() || std::ranges::none_of(there->second, [&](size_t one) { return apart(instance, found->second[one], false) < way; });
        }
        if (nearest && nobody_nearer(same_number, index)) {
          chosen.emplace_back(same_number, index);
          ++pairs.ordered;
          continue;
        }
      }
      for (int64_t neighbour = 0; neighbour < 27; ++neighbour) {
        const auto there = cells.find({cell[0] + (neighbour % 3) - 1, cell[1] + (neighbour / 3 % 3) - 1, cell[2] + (neighbour / 9) - 1});
        if (there == cells.end()) continue;
        for (const size_t one : there->second) {
          if (near_ones.size() > MOST_NEAR) break;
          if (!(apart(instance, found->second[one], false) <= reach)) continue;
          // The same thing drawn twice is one.
          if (std::ranges::none_of(near_ones, [&](size_t other) { return apart(found->second[one], found->second[other], false) < 1e-4; })) near_ones.push_back(one);
        }
      }
      if (near_ones.empty()) {
        ++pairs.alone;
        continue;
      }
      if (near_ones.size() > MOST_NEAR) {
        ++pairs.several;
        continue;
      }
      if (near_ones.size() > 1) {
        std::ranges::sort(near_ones, {}, [&](size_t one) { return apart(instance, found->second[one], true); });
        const double best = apart(instance, found->second[near_ones[0]], true);
        if (apart(instance, found->second[near_ones[1]], true) < (3.0 * best) + 0.02) {
          ++pairs.several;
          continue;
        }
      }
      if (near_ones.size() == 1 && !nobody_nearer(near_ones[0], index)) {
        ++pairs.alone;
        continue;
      }
      chosen.emplace_back(near_ones[0], index);
    }
    // Most of a mesh found nobody: it moves further than the reach (a volley), and who found one found a neighbour.
    if (2 * (pairs.alone - alone_before) > wanted.size()) {
      pairs.alone += chosen.size();
      continue;
    }
    // One earlier thing for two things now: neither is sure (but for a thing drawn twice).
    std::map<size_t, std::vector<size_t>> takers;
    for (const auto& [earlier, now] : chosen) takers[earlier].push_back(now);
    for (const auto& [earlier, now] : chosen) {
      if (std::ranges::any_of(takers[earlier], [&](size_t other) { return apart(wanted[now], wanted[other], false) > 1e-4; })) {
        ++pairs.several;
        continue;
      }
      ++pairs.sure;
      const Instance& instance = wanted[now];
      const Draw& draw = b.draws[instance.draw];
      std::copy_n(a.clip.begin() + static_cast<ptrdiff_t>(found->second[earlier].first), draw.vertices, pairs.before.begin() + static_cast<ptrdiff_t>(instance.first));
      pairs.words[pairs.draw_rows[instance.draw] + ((instance.first - draw.first) / draw.vertices)] = 2;
    }
  }
  return pairs;
}

template <typename T>
static ComPtr<ID3D11ShaderResourceView> BufferView(std::span<const T> values, DXGI_FORMAT format) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * sizeof(T)), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {values.data(), 0, 0};
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
                                                     .Buffer = {.FirstElement = 0, .NumElements = static_cast<UINT>(values.size())}};
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> view;
  if (const HRESULT result = device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()); FAILED(result)) GpuStop("the judge's buffer", result);
  if (const HRESULT result = device->CreateShaderResourceView(buffer.Get(), &view_desc, view.GetAddressOf()); FAILED(result)) GpuStop("the judge's view", result);
  return view;
}

static ComPtr<ID3D11Texture2D> Picture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT row_bytes = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {data, row_bytes, 0};
  ComPtr<ID3D11Texture2D> texture;
  if (const HRESULT result = device->CreateTexture2D(&desc, (data == nullptr) ? nullptr : &initial, texture.GetAddressOf()); FAILED(result)) GpuStop("a picture", result);
  return texture;
}

template <typename T>
static std::vector<T> ReadPicture(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  if (const HRESULT result = device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()); FAILED(result)) GpuStop("a picture's staging", result);
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (const HRESULT result = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped); FAILED(result)) GpuStop("a picture's readback", result);
  std::vector<T> out(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) std::memcpy(&out[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(T));
  context->Unmap(staging.Get(), 0);
  return out;
}

struct Truth {
  std::vector<Float4> motion;  // the least and, negative, the most of the motions there
  std::vector<Float4> place;   // w now, w then less it
  std::vector<uint32_t> instance;
  std::vector<float> word;
};

static ComPtr<ID3D11ShaderResourceView> SceneView(const Shot& shot) {
  const auto texture = Picture(shot.width, shot.height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, shot.depth.data(), shot.width * 4);
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
  return view;
}

// The second frame's triangles drawn with their earlier places, where the recorded depth is theirs.
static Truth DrawTruth(const Shot& a, const Shot& b, const Pairs& pairs) {
  static ComPtr<ID3D11VertexShader> vertex;
  static ComPtr<ID3D11PixelShader> pixel;
  if (!vertex) {
    const auto vs = CompileFile(source_folder / "judge.hlsl", "vertex_main", "vs_5_0", {{"RASTER", "1"}}, twattila_folder);
    const auto ps = CompileFile(source_folder / "judge.hlsl", "pixel_main", "ps_5_0", {{"RASTER", "1"}}, twattila_folder);
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, vertex.GetAddressOf());
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, pixel.GetAddressOf());
  }
  constexpr std::array<DXGI_FORMAT, 4> FORMATS = {DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_FLOAT};
  std::array<ComPtr<ID3D11Texture2D>, 4> pictures;
  std::array<ComPtr<ID3D11RenderTargetView>, 4> targets;
  std::array<ID3D11RenderTargetView*, 4> bound = {};
  context->ClearState();
  for (size_t index = 0; index < FORMATS.size(); ++index) {
    pictures[index] = Picture(b.width, b.height, FORMATS[index], D3D11_BIND_RENDER_TARGET);
    device->CreateRenderTargetView(pictures[index].Get(), nullptr, targets[index].GetAddressOf());
    bound[index] = targets[index].Get();
    const float clear = (index == 0 || index == 3) ? 1e30f : 0.f;
    const std::array<float, 4> colour = {clear, clear, clear, clear};
    context->ClearRenderTargetView(bound[index], colour.data());
  }
  D3D11_BLEND_DESC blend_desc = {.IndependentBlendEnable = TRUE};
  for (size_t index = 0; index < FORMATS.size(); ++index) {
    blend_desc.RenderTarget[index] = {.BlendEnable = (index == 0 || index == 3), .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_MIN,
                                      .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_MIN,
                                      .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  }
  ComPtr<ID3D11BlendState> blend;
  if (const HRESULT result = device->CreateBlendState(&blend_desc, blend.GetAddressOf()); FAILED(result)) GpuStop("the judge's blend state", result);
  struct Constants {
    std::array<uint32_t, 4> draw;
    std::array<float, 4> viewport;
    std::array<float, 4> jitter;
  };
  ComPtr<ID3D11Buffer> constants;
  constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  device->CreateBuffer(&CONSTANTS, nullptr, constants.GetAddressOf());
  const auto words_view = BufferView<uint32_t>(pairs.words, DXGI_FORMAT_R32_UINT);
  const auto scene = SceneView(b);
  context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
  context->OMSetBlendState(blend.Get(), nullptr, UINT_MAX);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->PSSetShader(pixel.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
  std::map<std::string, ComPtr<ID3D11RasterizerState>> states;
  size_t batch_first = 0;
  size_t batch_end = 0;
  for (size_t index = 0; index < b.draws.size(); ++index) {
    const Draw& draw = b.draws[index];
    if (draw.first >= batch_end) {
      // This draw's places and the next ones', as many as a batch holds (a larger draw: alone).
      batch_first = draw.first;
      for (size_t next = index; next < b.draws.size(); ++next) {
        const size_t end = b.draws[next].first + (b.draws[next].vertices * b.draws[next].instances);
        if (next != index && end - batch_first > batch_places) break;
        batch_end = end;
      }
      context->Flush();
      const auto now_view = BufferView<Float4>(std::span(b.clip).subspan(batch_first, batch_end - batch_first), DXGI_FORMAT_R32G32B32A32_FLOAT);
      const auto before_view = BufferView<Float4>(std::span(pairs.before).subspan(batch_first, batch_end - batch_first), DXGI_FORMAT_R32G32B32A32_FLOAT);
      const std::array<ID3D11ShaderResourceView*, 4> views = {now_view.Get(), before_view.Get(), words_view.Get(), scene.Get()};
      context->VSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    }
    ComPtr<ID3D11RasterizerState>& state = states[draw.raster.dump()];
    if (!state && !draw.raster.is_null()) {
      D3D11_RASTERIZER_DESC desc = {};
      const auto raw = draw.raster.get<std::vector<uint32_t>>();
      if (raw.size() * 4 == sizeof(desc)) std::memcpy(&desc, raw.data(), sizeof(desc));
      desc.ScissorEnable = FALSE;
      device->CreateRasterizerState(&desc, state.GetAddressOf());
    }
    context->RSSetState(state.Get());
    const auto& v = draw.viewport;
    const D3D11_VIEWPORT viewport = {.TopLeftX = v[0], .TopLeftY = v[1], .Width = v[2], .Height = v[3], .MinDepth = v[4], .MaxDepth = v[5]};
    context->RSSetViewports(1, &viewport);
    const Constants values = {.draw = {static_cast<uint32_t>(draw.first - batch_first), static_cast<uint32_t>(draw.vertices), static_cast<uint32_t>(pairs.draw_rows[index]), 0},
                              .viewport = {v[0], v[1], v[2], v[3]},
                              .jitter = {static_cast<float>(b.camera.Jitter(0)), static_cast<float>(b.camera.Jitter(1)), static_cast<float>(a.camera.Jitter(0)),
                                         static_cast<float>(a.camera.Jitter(1))}};
    context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
    context->Draw(static_cast<UINT>(draw.vertices * draw.instances), 0);
  }
  context->ClearState();
  return {.motion = ReadPicture<Float4>(pictures[0].Get()), .place = ReadPicture<Float4>(pictures[1].Get()), .instance = ReadPicture<uint32_t>(pictures[2].Get()),
          .word = ReadPicture<float>(pictures[3].Get())};
}

// Motion targets (null: none) as the add-on reads them.
static Given Resolve(const Shot& shot, const std::array<ID3D11Resource*, 3>& textures) {
  static ComPtr<ID3D11ComputeShader> kernel;
  if (!kernel) {
    const auto code = CompileFile(source_folder / "judge.hlsl", "compute_main", "cs_5_0", {}, twattila_folder);
    device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, kernel.GetAddressOf());
  }
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
  for (size_t index = 0; index < textures.size(); ++index) {
    if (textures[index] == nullptr) continue;
    if (const HRESULT result = device->CreateShaderResourceView(textures[index], nullptr, views[index].GetAddressOf()); FAILED(result)) GpuStop("a motion target's view", result);
  }
  views[3] = SceneView(shot);
  const auto out = Picture(shot.width, shot.height, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> out_view;
  device->CreateUnorderedAccessView(out.Get(), nullptr, out_view.GetAddressOf());
  context->ClearState();
  context->CSSetShader(kernel.Get(), nullptr, 0);
  for (UINT index = 0; index < views.size(); ++index) context->CSSetShaderResources(index, 1, views[index].GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, out_view.GetAddressOf(), nullptr);
  context->Dispatch((shot.width + 7) / 8, (shot.height + 7) / 8, 1);
  context->ClearState();
  return {.motion = ReadPicture<Float4>(out.Get())};
}

// The recorded motion of a frame's motion event: what moved on its own (the words), and over it what the upscaler got where the
// recorder has that (anti_aliasing.hpp "aa.motion": render pixels, x right, y down, without the jitter, as the truth's).
static std::optional<Given> Recorded(const Frame& frame, const Shot& shot) {
  const json* const event = MotionEvent(frame);
  if (event == nullptr) return std::nullopt;
  const json& named = (*event)["before"];
  const std::string site = (named.contains("aa.motion") ? "aa." : "ao.");
  const auto copy_of = [&](const std::string& name) -> std::optional<Copy> {
    const int index = named[name];  // -1: the recorder had no memory for it
    if (index >= 0 && static_cast<size_t>(index) < frame.copies.size()) {
      Copy copy = frame.copies[static_cast<size_t>(index)];
      if (!copy.multisampled && !copy.subresources.empty() && FillCopy(frame, &copy)) return copy;
    }
    std::printf("%s: %s is named, but its picture is not in the dump\n", frame.folder.string().c_str(), name.c_str());
    return std::nullopt;
  };
  std::array<ComPtr<ID3D11Resource>, 3> textures;
  constexpr std::array<const char*, 3> NAMES = {"redrawn", "drawn_motion", "drawn_depth"};
  for (size_t index = 0; index < NAMES.size(); ++index) {
    const std::string name = site + NAMES[index];
    if (!named.contains(name)) continue;
    const auto copy = copy_of(name);
    if (!copy) return std::nullopt;
    textures[index] = Make(*copy);
    if (!textures[index]) {
      std::printf("%s could not be made\n", name.c_str());
      return std::nullopt;
    }
  }
  Given given = Resolve(shot, {textures[0].Get(), textures[1].Get(), textures[2].Get()});
  if (site == "ao.") return given;
  const auto motion = copy_of("aa.motion");
  if (!motion) return std::nullopt;
  const Subresource& level = motion->subresources[0];
  const auto format = static_cast<DXGI_FORMAT>(motion->desc["Format"].get<int>());
  size_t texel = 0;
  switch (format) {
    case DXGI_FORMAT_R16G16_FLOAT:       texel = 4; break;
    case DXGI_FORMAT_R32G32_FLOAT:       texel = 8; break;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: texel = 16; break;
    default:                             break;
  }
  if (texel == 0 || level.width < shot.width || level.height < shot.height) {
    std::printf("aa.motion: format %d, %u x %u: not one to read (%u x %u wanted)\n", static_cast<int>(format), level.width, level.height, shot.width, shot.height);
    return std::nullopt;
  }
  for (UINT y = 0; y < shot.height; ++y) {
    for (UINT x = 0; x < shot.width; ++x) {
      const uint8_t* const from = level.data.data() + (size_t{y} * level.row_bytes) + (x * texel);
      Float4& own = given.motion[(size_t{y} * shot.width) + x];
      if (texel == 4) {
        std::array<uint16_t, 2> halves = {};
        std::memcpy(halves.data(), from, 4);
        own.x = DirectX::PackedVector::XMConvertHalfToFloat(halves[0]);
        own.y = DirectX::PackedVector::XMConvertHalfToFloat(halves[1]);
      } else {
        std::memcpy(&own, from, 8);  // x and y; z keeps the word
      }
    }
  }
  given.finished = true;
  return given;
}

struct Counts {
  size_t known = 0;
  size_t known_right = 0;
  size_t standing = 0;
  size_t standing_right = 0;
  size_t moving = 0;
  size_t moving_right = 0;
  size_t moving_unnamed = 0;  // moving, and the add-on has nothing there
  size_t not_judged = 0;
  double worst = 0.0;  // of the known ones
  size_t worse = 0;    // moving, and further off than with nothing written
  double along = 0.0;  // G5, over the right ones: own x true, true x true
  double square = 0.0;
  size_t scaled = 0;
};

struct Verdict {
  std::map<uint32_t, Counts> shaders;
  size_t surface = 0;
  size_t judged = 0;
  size_t two_motions = 0;
  size_t sky = 0;  // of a finished motion
  size_t sky_right = 0;
  double sky_worst = 0.0;
  double far_plane = 0.0;  // how far the motion of a place on the far plane is from the sky's, at most
  bool still = false;      // both cameras are the same but for the jitter, and the motion is a finished one
  size_t standing = 0;     // then: what stands to 0.01 px, its own motion's sum and how many have exactly none
  size_t exactly_zero = 0;
  size_t unwritten = 0;       // of them: nothing written on its own, and how many of those have exactly none
  size_t unwritten_none = 0;
  size_t none = 0;  // pixels, the sky's too, whose finished motion is exactly 0
  std::array<double, 2> rest = {};
  double camera_motion = 0.0;  // its largest, pixels
  size_t no_owner = 0;
  double worst_floor = 0.0;
  double largest_known_error = 0.0;
  std::set<std::string> failed;  // bars, and "G3 <shader>"
};

// One step of a motion stored in 16-bit floats.
static double HalfStep(double x, double y) {
  const auto step = [](double value) { return std::exp2(std::floor(std::log2(std::max(std::abs(value), 1e-6))) - 10.0); };
  return std::hypot(step(x), step(y));
}

// The motion of what is as far away as can be at a pixel: the camera's turn alone.
static std::array<double, 2> SkyMotion(const Shot& a, const Shot& b, UINT x, UINT y) {
  const double ndc_x = ((double(x) + 0.5) / b.width * 2.0) - 1.0;
  const double ndc_y = 1.0 - ((double(y) + 0.5) / b.height * 2.0);
  Double3 way = {};
  const Double3 near_one = b.camera.FromClip(ndc_x, ndc_y, 1.0);
  const Double3 far_one = b.camera.FromClip(ndc_x * 2.0, ndc_y * 2.0, 2.0);
  for (size_t axis = 0; axis < 3; ++axis) way[axis] = far_one[axis] - near_one[axis];
  const auto before = [&](size_t row) { return (a.camera.Row(row, 0) * way[0]) + (a.camera.Row(row, 1) * way[1]) + (a.camera.Row(row, 2) * way[2]); };
  return {(((before(0) / before(3)) - a.camera.Jitter(0)) - (ndc_x - b.camera.Jitter(0))) * 0.5 * b.width,
          (((before(1) / before(3)) - a.camera.Jitter(1)) - (ndc_y - b.camera.Jitter(1))) * -0.5 * b.height};
}

static Verdict Judge(const Shot& a, const Shot& b, const Pairs& pairs, const Truth& truth, const Given& given, const std::set<uint32_t>& allowed, bool print) {
  Verdict verdict;
  const double jitter_x = b.camera.Jitter(0);
  const double jitter_y = b.camera.Jitter(1);
  const double before_jitter_x = a.camera.Jitter(0);
  const double before_jitter_y = a.camera.Jitter(1);
  const double reach = std::max({std::abs(double(b.camera.c[0])), std::abs(double(b.camera.c[1])), std::abs(double(b.camera.c[2]))});
  const double pixels_a_metre = double(b.camera.c[20]) * 0.5 * b.width;  // at w = 1
  std::array<double, 4> earlier_eye = {};  // the last camera's rows with places from this frame's eye
  for (size_t row = 0; row < 4; ++row) {
    earlier_eye[row] = (a.camera.Row(row, 0) * double(b.camera.c[0])) + (a.camera.Row(row, 1) * double(b.camera.c[1])) + (a.camera.Row(row, 2) * double(b.camera.c[2])) + a.camera.Row(row, 3);
  }
  // The camera's motion of a place, in doubles.
  const auto camera_motion = [&](double ndc_x, double ndc_y, double w) -> std::array<double, 2> {
    const Double3 place = b.camera.FromClip(ndc_x * w, ndc_y * w, w);
    std::array<double, 4> clip = {};
    for (size_t row = 0; row < 4; ++row) clip[row] = (a.camera.Row(row, 0) * place[0]) + (a.camera.Row(row, 1) * place[1]) + (a.camera.Row(row, 2) * place[2]) + earlier_eye[row];
    return {(((clip[0] / clip[3]) - before_jitter_x) - (ndc_x - jitter_x)) * 0.5 * b.width, (((clip[1] / clip[3]) - before_jitter_y) - (ndc_y - jitter_y)) * -0.5 * b.height};
  };
  const double far_w = double(b.camera.c[31]) / (1.0 - double(b.camera.c[30]));  // where the depth is 1 (c7: depth = z + w' / w)
  // The same eye, projection, depth and w rows bit by bit, and the same x and y rows less the jitter.
  verdict.still = given.finished;
  for (const size_t at : {0, 1, 2, 20, 25, 44, 45, 46, 47, 48, 49, 50, 51}) verdict.still = verdict.still && a.camera.c[at] == b.camera.c[at];
  for (const size_t row : {0, 1}) {
    for (size_t column = 0; column < 3; ++column) {
      const double before = a.camera.Row(row, column) - (a.camera.Jitter(row) * a.camera.Row(3, column));
      const double now = b.camera.Row(row, column) - (b.camera.Jitter(row) * b.camera.Row(3, column));
      verdict.still = verdict.still && std::abs(before - now) <= 1e-6;
    }
  }
  for (UINT y = 0; y < b.height; ++y) {
    for (UINT x = 0; x < b.width; ++x) {
      const size_t at = (size_t{y} * b.width) + x;
      const double ndc_x = ((double(x) + 0.5) / b.width * 2.0) - 1.0;
      const double ndc_y = 1.0 - ((double(y) + 0.5) / b.height * 2.0);
      if (b.depth[at] >= 1.f) {
        if (given.finished) {
          const auto sky = SkyMotion(a, b, x, y);
          const double error = std::hypot(double(given.motion[at].x) - sky[0], double(given.motion[at].y) - sky[1]);
          ++verdict.sky;
          verdict.none += (given.motion[at].x == 0.f && given.motion[at].y == 0.f) ? 1 : 0;
          verdict.sky_right += (error <= std::max(PIXEL_BAR, HalfStep(sky[0], sky[1]))) ? 1 : 0;
          verdict.sky_worst = std::max(verdict.sky_worst, error);
          if (far_w > 0.0 && std::isfinite(far_w)) {
            const auto far_one = camera_motion(ndc_x, ndc_y, far_w);
            verdict.far_plane = std::max(verdict.far_plane, std::hypot(far_one[0] - sky[0], far_one[1] - sky[1]));
          }
        }
        continue;
      }
      ++verdict.surface;
      if (truth.instance[at] == 0) {
        ++verdict.no_owner;
        continue;
      }
      Counts& counts = verdict.shaders[pairs.shaders[truth.instance[at] - 1]];
      if (truth.word[at] != 2.f) {
        ++counts.not_judged;
        continue;
      }
      const double w = truth.place[at].x;
      const Float4& motions = truth.motion[at];
      const double nearer = std::min(w, w + double(truth.place[at].y));  // of both frames' distances
      const double bar = std::max(PIXEL_BAR, (FLOOR_STEPS * (reach + nearer) * pixels_a_metre / nearer) + HalfStep(motions.x, motions.y));
      if (-double(motions.z) - double(motions.x) > bar || -double(motions.w) - double(motions.y) > bar) {
        ++verdict.two_motions;
        ++counts.not_judged;
        continue;
      }
      ++verdict.judged;
      verdict.worst_floor = std::max(verdict.worst_floor, bar);
      const auto [camera_x, camera_y] = camera_motion(ndc_x, ndc_y, w);
      verdict.camera_motion = std::max(verdict.camera_motion, std::hypot(camera_x, camera_y));
      const Float4& own = given.motion[at];
      verdict.none += (given.finished && own.x == 0.f && own.y == 0.f) ? 1 : 0;
      const bool known = own.z == 2.f;
      const bool final_one = known || given.finished;
      const double error = std::hypot((final_one ? double(own.x) : camera_x) - motions.x, (final_one ? double(own.y) : camera_y) - motions.y);
      const bool right = error <= bar;
      if (known) {
        ++counts.known;
        counts.known_right += right ? 1 : 0;
        counts.worst = std::max(counts.worst, error);
      }
      if (right && final_one) {
        counts.along += (double(own.x) * motions.x) + (double(own.y) * motions.y);
        counts.square += (double(motions.x) * motions.x) + (double(motions.y) * motions.y);
        ++counts.scaled;
      }
      if (verdict.still && std::hypot(double(motions.x), double(motions.y)) <= 0.01) {
        ++verdict.standing;
        verdict.rest[0] += own.x;
        verdict.rest[1] += own.y;
        verdict.exactly_zero += (own.x == 0.f && own.y == 0.f) ? 1 : 0;
        verdict.unwritten += (own.z == 0.f) ? 1 : 0;
        verdict.unwritten_none += (own.z == 0.f && own.x == 0.f && own.y == 0.f) ? 1 : 0;
      }
      if (const double alone = std::hypot(camera_x - motions.x, camera_y - motions.y); alone > bar) {
        ++counts.moving;
        counts.worse += (error <= alone + bar) ? 0 : 1;
        counts.moving_right += right ? 1 : 0;
        counts.moving_unnamed += (own.z == 0.f) ? 1 : 0;
      } else {
        ++counts.standing;
        counts.standing_right += right ? 1 : 0;
      }
    }
  }
  const auto below = [](size_t right, size_t all, size_t least, double share) { return all >= least && double(right) < share * double(all); };
  const auto fail = [&](const std::string& bar, const std::string& who) {
    verdict.failed.insert(bar);
    verdict.failed.insert(std::format("{} {}", bar, who));
  };
  const auto hidden = [](const Counts& counts) { return counts.not_judged >= 500 && 10 * counts.not_judged > counts.not_judged + counts.standing + counts.moving; };
  // A finished motion that came without words: G1 has nothing to hold it to.
  const bool wordless = given.finished && std::ranges::none_of(given.motion, [](const Float4& own) { return own.z != 0.f; });
  const auto worse = [&](const Counts& counts) { return wordless && counts.moving >= 500 && 1000 * counts.worse > counts.moving; };
  size_t moving = 0;
  size_t let_go_pixels = 0;
  Counts rest;  // of the shaders with too few pixels for a bar of their own
  for (const auto& [shader, counts] : verdict.shaders) {
    const bool let_go = allowed.contains(shader);
    const bool g1 = below(counts.known_right, counts.known, 1000, 0.999);
    const bool g2 = below(counts.standing_right, counts.standing, 1000, 0.999);
    const bool g3 = below(counts.moving_right, counts.moving, 500, 0.95);
    const bool g4 = hidden(counts);
    // G5: the share of the true motion that is there, within 1 % (each pixel's own bar lets 5 % pass under 2 px).
    const bool measured = counts.scaled >= 500 && counts.square > 0.0025 * double(counts.scaled);
    const double scale = measured ? counts.along / counts.square : 0.0;
    const bool g5 = measured && std::abs(scale - 1.0) > 0.01;
    if (g5 && !let_go) fail("G5", std::format("{:08X}", shader));
    if (worse(counts)) fail("G3", std::format("{:08X} worse than nothing written", shader));
    let_go_pixels += let_go ? counts.not_judged : 0;
    moving += counts.moving;
    verdict.largest_known_error = std::max(verdict.largest_known_error, counts.worst);
    if (g1) fail("G1", std::format("{:08X}", shader));
    if (g2) fail("G2", std::format("{:08X}", shader));
    if (g3 && !let_go) fail("G3", std::format("{:08X}", shader));
    if (g4 && !let_go) fail("G4", std::format("{:08X}", shader));
    if (counts.known < 1000) {
      rest.known += counts.known;
      rest.known_right += counts.known_right;
    }
    if (counts.standing < 1000) {
      rest.standing += counts.standing;
      rest.standing_right += counts.standing_right;
    }
    if (counts.moving < 500 && !let_go) {
      rest.moving += counts.moving;
      rest.moving_right += counts.moving_right;
      rest.worse += counts.worse;
    }
    if (counts.not_judged < 500 && 10 * counts.not_judged > counts.not_judged + counts.standing + counts.moving && !let_go) rest.not_judged += counts.not_judged;
    if (print) {
      std::printf("  %08X known %zu (%zu right, worst %.3f px), standing %zu (%zu), moving %zu (%zu, nothing written at %zu), %s, not judged %zu%s%s%s%s%s\n", shader,
                  counts.known, counts.known_right, counts.worst, counts.standing, counts.standing_right, counts.moving, counts.moving_right, counts.moving_unnamed,
                  (measured ? std::format("scale {:.4f} of {:.2f} px", scale, std::sqrt(counts.square / double(counts.scaled))) : std::string("no scale")).c_str(), counts.not_judged, (g5 ? (let_go ? "  SCALE (allowed)" : "  G5 SCALE") : ""),
                  (g1 ? "  G1" : ""), (g2 ? "  G2" : ""), (g3 ? (let_go ? "  MISSING (allowed)" : "  G3 MISSING") : ""), (g4 ? (let_go ? "  NOT JUDGED (allowed)" : "  G4 NOT JUDGED") : ""));
    }
  }
  if (print) {
    std::printf("  the small ones together: known %zu (%zu right), standing %zu (%zu), moving %zu (%zu), not judged %zu\n", rest.known, rest.known_right, rest.standing, rest.standing_right,
                rest.moving, rest.moving_right, rest.not_judged);
  }
  if (below(rest.known_right, rest.known, 1000, 0.999)) fail("G1", "the small ones");
  if (below(rest.standing_right, rest.standing, 1000, 0.999)) fail("G2", "the small ones");
  if (below(verdict.sky_right, verdict.sky, 1000, 0.999)) fail("G2", "the sky");
  if (below(rest.moving_right, rest.moving, 500, 0.95)) fail("G3", "the small ones");
  if (worse(rest)) fail("G3", "the small ones worse than nothing written");
  if (verdict.still && below(verdict.unwritten_none, verdict.unwritten, 1000, 0.999)) fail("G2", "the still camera");
  if (verdict.still && verdict.standing >= 1000
      && !std::ranges::all_of(verdict.rest, [&](double sum) { return std::abs(sum / double(verdict.standing)) <= 0.01; })) {
    fail("G2", "the still camera");
  }
  if (rest.not_judged > std::max<size_t>(500, verdict.surface / 1000)) fail("G4", "the small ones");
  for (const auto* shot : {&a, &b}) {
    for (const uint32_t shader : shot->not_run) {
      if (!allowed.contains(shader)) fail("G4", std::format("{:08X} not run", shader));
    }
  }
  if (a.counts_apart != 0 || b.counts_apart != 0) fail("G4", "more triangles than the game counted");
  if (10 * verdict.judged < 9 * (verdict.surface - let_go_pixels)) fail("G4", "under 90 % judged");
  if (100 * verdict.no_owner > verdict.surface) fail("G4", "over 1 % no draw's");
  if (moving < 500) fail("G4", "nothing moves");
  return verdict;
}

static void PrintVerdict(const std::string& what, const Verdict& verdict) {
  std::string failed;
  for (const auto& bar : verdict.failed) failed += std::format("{}{}", (failed.empty() ? "" : ", "), bar);
  std::printf("%s: %zu pixels with a depth, %zu judged, %zu two motions in one place, %zu no draw's, %s; largest bar %.3f px; the camera's own motion at most %.1f px; %s\n", what.c_str(),
              verdict.surface, verdict.judged, verdict.two_motions, verdict.no_owner,
              (verdict.sky == 0 ? std::string("no sky looked at") : std::format("the sky {} of {} right (worst {:.3f} px; the far plane's own motion is up to {:.3f} px from the sky's)", verdict.sky_right,
                                                                                verdict.sky, verdict.sky_worst, verdict.far_plane)).c_str(),
              verdict.worst_floor, verdict.camera_motion, (failed.empty() ? "PASS" : ("fails " + failed).c_str()));
  if (verdict.none != 0 && verdict.none == verdict.judged + verdict.sky && verdict.camera_motion >= 2.0) {
    std::printf("  the motion is 0 everywhere although the camera moved: the add-on started again there (a cut, or no DLSS in the frame before), no verdict\n");
  }
  if (verdict.camera_motion < 2.0) std::printf("  the camera (nearly) stood still: its part of the motion is not judged\n");
  if (verdict.still) {
    const double all = double(std::max<size_t>(verdict.standing, 1));
    std::printf("  both cameras are the same: the mean motion of %zu pixels that stand is %.4f, %.4f px, %.2f %% have exactly none\n", verdict.standing, verdict.rest[0] / all, verdict.rest[1] / all,
                100.0 * double(verdict.exactly_zero) / all);
  }
}

static void PrintShot(const char* name, const Shot& shot) {
  size_t instances = 0;
  for (const auto& draw : shot.draws) instances += draw.instances;
  std::printf("%s: %u x %u, %zu draws, %zu instances, %zu vertices; %zu with another camera, %zu drawn again by the add-on, %zu left out\n", name, shot.width, shot.height, shot.draws.size(), instances,
              shot.clip.size(), shot.other_cameras, shot.drawn_again, shot.left_out);
  for (const auto& [why, count] : shot.why) std::printf("  left out, %s: %zu\n", why.c_str(), count);
}

struct Judged {
  Shot a;
  Shot b;
  Pairs pairs;
  Truth truth;
};

static bool Load(const fs::path& path, Frame* frame) {
  if (!LoadFrame(path, frame, true)) return false;
  const json& manifest = frame->manifest;
  if (!manifest.value("draws", false)) {
    std::printf("%s: not a \"draws\" frame\n", path.string().c_str());
    return false;
  }
  // Every member Take and Recorded read (pass_dump.hpp HostState, AddEvent, Work): a recorder that writes another form is refused by name.
  static const std::array<json::json_pointer, 20> READ = {
      "/index"_json_pointer, "/copies"_json_pointer, "/before"_json_pointer, "/values"_json_pointer, "/host/draw"_json_pointer, "/host/om/dsv"_json_pointer,
      "/host/om/rtv"_json_pointer, "/host/om/uav"_json_pointer, "/host/om/depth_stencil"_json_pointer, "/host/vs/shader"_json_pointer, "/host/vs/srv"_json_pointer,
      "/host/vs/cb"_json_pointer, "/host/hs/shader"_json_pointer, "/host/ds/shader"_json_pointer, "/host/gs/shader"_json_pointer, "/host/rs/viewports"_json_pointer,
      "/host/rs/state"_json_pointer, "/host/ia/layout"_json_pointer, "/host/ia/vb"_json_pointer, "/host/ia/ib"_json_pointer};
  if (manifest.value("version", 0) != 1 || !manifest.contains("present") || !manifest.contains("stats") || manifest["stats"].empty() || manifest["events"].empty()) {
    std::printf("%s: version %d, not the form this test reads (1, with stats and events)\n", path.string().c_str(), manifest.value("version", 0));
    return false;
  }
  for (const auto& event : manifest["events"]) {
    const auto missing = std::ranges::find_if(READ, [&](const auto& member) { return !event.contains(member); });
    if (missing == READ.end()) continue;
    std::printf("%s: an event without %s: another recorder's form\n", path.string().c_str(), missing->to_string().c_str());
    return false;
  }
  return true;
}

static bool Prepare(Frame* first, Frame* second, Judged* judged) {
  if (!Take(first, &judged->a) || !Take(second, &judged->b)) return false;
  PrintShot("the frame before", judged->a);
  PrintShot("the frame", judged->b);
  const auto reach = Reach(judged->a, judged->b);
  if (!reach) return false;
  judged->pairs = Pair(judged->a, judged->b, *reach);
  std::vector<Float4>().swap(judged->a.clip);  // its places stand in pairs.before now
  std::printf("an instance is looked for within %.3f m: %zu sure (%zu by their draw's order), %zu with none of their equals near, %zu with several\n", *reach, judged->pairs.sure, judged->pairs.ordered, judged->pairs.alone, judged->pairs.several);
  judged->truth = DrawTruth(judged->a, judged->b, judged->pairs);
  return true;
}

// ---- The self test ---------------------------------------------------------------------------------------------------

// What the motion pass is told wrong.
enum class Fault : uint8_t { NONE, NOTHING, TURNED, NEIGHBOUR, ONE_LEFT_OUT, OTHER_CAMERA };

struct Scene {
  static constexpr UINT WIDTH = 1920;
  static constexpr UINT HEIGHT = 1080;
  static constexpr UINT TARGET_WIDTH = 2560;  // the targets keep the display's size at a DLSS render scale
  static constexpr UINT TARGET_HEIGHT = 1440;
  static constexpr size_t KINDS = 6;  // standing, men, a strip, leaves with holes, posts, grass
  struct Kind {
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11VertexShader> motion_vertex;
    ComPtr<ID3D11PixelShader> motion_pixel;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11InputLayout> motion_layout;
    uint32_t hash = 0;
  };
  std::array<Kind, KINDS> kinds;
  ComPtr<ID3D11Buffer> corners;
  ComPtr<ID3D11Buffer> indices;
  ComPtr<ID3D11Buffer> places;
  ComPtr<ID3D11Buffer> before_places;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> before_camera;
  std::array<ComPtr<ID3D11Texture2D>, 3> pictures;
  std::array<ComPtr<ID3D11RenderTargetView>, 3> targets;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11ShaderResourceView> depth_read;
  ComPtr<ID3D11ComputeShader> hand_over;                          // the add-on's aa_dlaa_prepare
  DXGI_FORMAT handed_format = DXGI_FORMAT_R32G32B32A32_FLOAT;  // dlaa_bridge.hpp motion_share: this, R32G32_FLOAT or R16G16_FLOAT
  ComPtr<ID3D11DepthStencilState> depth_kept;
  ComPtr<ID3D11RasterizerState> two_sided;
};

// A set of equal things: the mesh's part, and who stands where at a frame.
struct Things {
  size_t kind = 0;
  UINT first_index = 0;
  UINT index_count = 0;
  bool strip = false;
  bool moves = false;
  std::vector<Float4> places;         // in the frame's own order
  std::vector<Float4> before_places;  // the same things' a frame earlier
};

constexpr UINT MOST_PLACES = 512;

static std::vector<Things> ThingsAt(int frame) {
  std::vector<Things> all(7);
  const auto where = [](size_t index, double time) -> Float4 { return {static_cast<float>(292.0 + (1.5 * double(index % 10)) + (1.2 * time)), 0.f, static_cast<float>(207.0 + (1.6 * double(index / 10))), static_cast<float>(double(index) + (5.0 * time))}; };
  const double now = double(frame) / 30.0;
  const double before = double(frame - 1) / 30.0;
  all[0] = {.kind = 0, .first_index = 46, .index_count = 6, .places = {{300.f, 0.f, 260.f, 0.f}}};
  all[1] = {.kind = 0, .first_index = 0, .index_count = 36};
  for (int index = 0; index < 40; ++index) all[1].places.push_back({286.f + (3.f * float(index % 10)), 0.f, 222.f + (5.f * float(index / 10)), 0.f});
  all[2] = {.kind = 1, .first_index = 0, .index_count = 36, .moves = true};
  std::vector<size_t> order(60);
  for (size_t index = 0; index < order.size(); ++index) order[index] = index;
  std::shuffle(order.begin(), order.end(), std::mt19937(static_cast<uint32_t>(frame)));
  for (const size_t index : order) {
    all[2].places.push_back(where(index, now));
    all[2].before_places.push_back(where(index, before));
  }
  all[3] = {.kind = 2, .first_index = 42, .index_count = 4, .strip = true, .moves = true};
  all[4] = {.kind = 3, .first_index = 36, .index_count = 6, .moves = true};
  all[5] = {.kind = 4, .first_index = 0, .index_count = 36, .moves = true};
  for (int index = 0; index < 6; ++index) {
    const float x = 293.f + (2.5f * float(index));
    all[3].places.push_back({x + static_cast<float>(3.0 * now), 2.5f, 206.f, static_cast<float>(4.0 * now)});
    all[3].before_places.push_back({x + static_cast<float>(3.0 * before), 2.5f, 206.f, static_cast<float>(4.0 * before)});
    all[4].places.push_back({x, 4.f + static_cast<float>(2.0 * now), 206.5f, static_cast<float>(3.0 * now)});
    all[4].before_places.push_back({x, 4.f + static_cast<float>(2.0 * before), 206.5f, static_cast<float>(3.0 * before)});
  }
  order.resize(10);
  for (size_t index = 0; index < order.size(); ++index) order[index] = index;
  std::shuffle(order.begin(), order.end(), std::mt19937(static_cast<uint32_t>(frame)));
  for (const size_t index : order) {
    all[5].places.push_back({296.f + (0.3f * float(index)) + static_cast<float>(3.0 * now), 0.f, 204.5f, 0.f});
    all[5].before_places.push_back({296.f + (0.3f * float(index)) + static_cast<float>(3.0 * before), 0.f, 204.5f, 0.f});
  }
  // 300 equal tufts 0.24 m apart, in one order, that sway.
  all[6] = {.kind = 5, .first_index = 36, .index_count = 6, .moves = true};
  for (int index = 0; index < 300; ++index) {
    const float x = 302.f + (0.24f * float(index % 20));
    const float z = 203.f + (0.24f * float(index / 20));
    all[6].places.push_back({x, 0.f, z, static_cast<float>((0.4 * double(index)) + (3.0 * now))});
    all[6].before_places.push_back({x, 0.f, z, static_cast<float>((0.4 * double(index)) + (3.0 * before))});
  }
  for (auto& things : all) {
    if (!things.moves) things.before_places = things.places;
  }
  return all;
}

static std::array<float, 120> CameraAt(int frame, bool jittered = true) {
  std::array<float, 120> c = {};
  const auto row = [&](size_t at, double x, double y, double z, double w) {
    c[at * 4] = static_cast<float>(x);
    c[(at * 4) + 1] = static_cast<float>(y);
    c[(at * 4) + 2] = static_cast<float>(z);
    c[(at * 4) + 3] = static_cast<float>(w);
  };
  const double time = double(frame) / 30.0;
  const double way = still_camera ? 0.4 : time;
  const std::array<double, 3> eye = {300.0 + (2.0 * way), 4.5, 196.0 + (1.0 * way)};
  const double yaw = 0.05 + (0.15 * way) + (0.5 * way * way);  // faster and faster: a motion of the frame before is another one
  const double pitch = -0.12;
  const std::array<double, 3> forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const std::array<double, 3> right = {std::cos(yaw), 0.0, -std::sin(yaw)};
  const std::array<double, 3> up = {-std::sin(yaw) * std::sin(pitch), std::cos(pitch), -std::cos(yaw) * std::sin(pitch)};
  constexpr double SCALE_Y = 1.7;
  constexpr double SCALE_X = SCALE_Y * Scene::HEIGHT / Scene::WIDTH;
  constexpr double NEAR_PLANE = 0.3;
  constexpr double FAR_PLANE = 2000.0;
  constexpr double DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  const double jitter_x = !jittered ? 0.0 : (((frame % 2 == 0) ? 0.35 : -0.2) * 2.0 / Scene::WIDTH);
  const double jitter_y = !jittered ? 0.0 : (((frame % 3 == 0) ? 0.4 : -0.3) * 2.0 / Scene::HEIGHT);
  const auto from_eye = [&](const std::array<double, 3>& axis) { return -((axis[0] * eye[0]) + (axis[1] * eye[1]) + (axis[2] * eye[2])); };
  row(0, eye[0], eye[1], eye[2], 0.0);
  row(5, SCALE_X, 0.0, jitter_x, 0.0);
  row(6, 0.0, SCALE_Y, jitter_y, 0.0);
  row(7, 0.0, 0.0, DEPTH_SCALE, -DEPTH_SCALE * NEAR_PLANE);
  row(8, 0.0, 0.0, 1.0, 0.0);
  const double w = from_eye(forward);
  row(9, (SCALE_X * right[0]) + (jitter_x * forward[0]), (SCALE_X * right[1]) + (jitter_x * forward[1]), (SCALE_X * right[2]) + (jitter_x * forward[2]),
      (SCALE_X * from_eye(right)) + (jitter_x * w));
  row(10, (SCALE_Y * up[0]) + (jitter_y * forward[0]), (SCALE_Y * up[1]) + (jitter_y * forward[1]), (SCALE_Y * up[2]) + (jitter_y * forward[2]),
      (SCALE_Y * from_eye(up)) + (jitter_y * w));
  row(11, DEPTH_SCALE * forward[0], DEPTH_SCALE * forward[1], DEPTH_SCALE * forward[2], (DEPTH_SCALE * w) - (DEPTH_SCALE * NEAR_PLANE));
  row(12, forward[0], forward[1], forward[2], w);
  c[26 * 4] = static_cast<float>(time);
  row(27, Scene::WIDTH, Scene::HEIGHT, 0.0, 0.0);
  row(29, Scene::WIDTH, Scene::HEIGHT, 1.0 / Scene::WIDTH, 1.0 / Scene::HEIGHT);
  return c;
}

static Scene MakeScene() {
  Scene s;
  constexpr std::array<const char*, Scene::KINDS> NUMBERS = {"0", "1", "2", "3", "4", "5"};
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 3> ELEMENTS = {{
      {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32_FLOAT, .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA},
      {.SemanticName = "PLACE", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = 1, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
      {.SemanticName = "BEFORE_PLACE", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = 2, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
  }};
  const fs::path file = source_folder / "scene.hlsl";
  for (size_t index = 0; index < Scene::KINDS; ++index) {
    auto& kind = s.kinds[index];
    const D3D_SHADER_MACRO number = {"KIND", NUMBERS[index]};
    const auto vs = CompileFile(file, "vertex_main", "vs_5_0", {number}, source_folder);
    const auto ps = CompileFile(file, "pixel_main", "ps_5_0", {number}, source_folder);
    const auto motion_vs = CompileFile(file, "vertex_main", "vs_5_0", {number, {"MOTION", "1"}}, source_folder);
    const auto motion_ps = CompileFile(file, "pixel_main", "ps_5_0", {number, {"MOTION", "1"}}, source_folder);
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, kind.vertex.GetAddressOf());
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, kind.pixel.GetAddressOf());
    device->CreateVertexShader(motion_vs->GetBufferPointer(), motion_vs->GetBufferSize(), nullptr, kind.motion_vertex.GetAddressOf());
    device->CreatePixelShader(motion_ps->GetBufferPointer(), motion_ps->GetBufferSize(), nullptr, kind.motion_pixel.GetAddressOf());
    device->CreateInputLayout(ELEMENTS.data(), 2, vs->GetBufferPointer(), vs->GetBufferSize(), kind.layout.GetAddressOf());
    device->CreateInputLayout(ELEMENTS.data(), 3, motion_vs->GetBufferPointer(), motion_vs->GetBufferSize(), kind.motion_layout.GetAddressOf());
    const auto bytes = [](const ComPtr<ID3DBlob>& blob) {
      const auto* data = static_cast<const uint8_t*>(blob->GetBufferPointer());
      return std::vector<uint8_t>(data, data + blob->GetBufferSize());
    };
    const auto code = bytes(vs);
    kind.hash = renodx::utils::hash::ComputeCRC32(code.data(), code.size());
    auto& dump_state = dump::internal::state;
    const std::unique_lock lock(dump_state.mutex);
    dump_state.shaders[reinterpret_cast<uintptr_t>(kind.vertex.Get())] = code;
    dump_state.shaders[reinterpret_cast<uintptr_t>(kind.pixel.Get())] = bytes(ps);
    dump_state.layouts[reinterpret_cast<uintptr_t>(kind.layout.Get())] =
        std::format(R"([{{"semantic":"POSITION","index":0,"format":{},"slot":0,"offset":0,"stride":12,"step_rate":0}},)"
                    R"({{"semantic":"PLACE","index":0,"format":{},"slot":1,"offset":0,"stride":16,"step_rate":1}}])",
                    static_cast<int>(DXGI_FORMAT_R32G32B32_FLOAT), static_cast<int>(DXGI_FORMAT_R32G32B32A32_FLOAT));
  }
  const auto buffer = [](const void* data, size_t bytes, UINT bind, ComPtr<ID3D11Buffer>* made) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {data, 0, 0};
    device->CreateBuffer(&desc, (data == nullptr) ? nullptr : &initial, made->GetAddressOf());
  };
  // A box 0.4 wide and 1.7 high, the ground, a leaf / sign.
  std::vector<float> corners;
  for (int corner = 0; corner < 8; ++corner) {
    for (const float value : {((corner & 1) != 0) ? 0.2f : -0.2f, ((corner & 2) != 0) ? 1.7f : 0.f, ((corner & 4) != 0) ? 0.2f : -0.2f}) corners.push_back(value);
  }
  corners.insert(corners.end(), {-0.8f, -0.5f, 0.f, 0.8f, -0.5f, 0.f, -0.8f, 0.5f, 0.f, 0.8f, 0.5f, 0.f});
  corners.insert(corners.end(), {-90.f, 0.f, -90.f, 90.f, 0.f, -90.f, -90.f, 0.f, 90.f, 90.f, 0.f, 90.f});
  constexpr std::array<uint16_t, 52> INDICES = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6,
                                                1, 3, 5, 3, 7, 5, 8, 9, 10, 9, 11, 10, 8, 9, 10, 11, 12, 13, 14, 13, 15, 14};
  buffer(corners.data(), corners.size() * 4, D3D11_BIND_VERTEX_BUFFER, &s.corners);
  buffer(INDICES.data(), sizeof(INDICES), D3D11_BIND_INDEX_BUFFER, &s.indices);
  buffer(nullptr, MOST_PLACES * sizeof(Float4), D3D11_BIND_VERTEX_BUFFER, &s.places);
  buffer(nullptr, MOST_PLACES * sizeof(Float4), D3D11_BIND_VERTEX_BUFFER, &s.before_places);
  buffer(nullptr, 480, D3D11_BIND_CONSTANT_BUFFER, &s.camera);
  buffer(nullptr, 480, D3D11_BIND_CONSTANT_BUFFER, &s.before_camera);
  for (size_t index = 0; index < s.pictures.size(); ++index) {
    s.pictures[index] = Picture(Scene::TARGET_WIDTH, Scene::TARGET_HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    device->CreateRenderTargetView(s.pictures[index].Get(), nullptr, s.targets[index].GetAddressOf());
  }
  s.depth = Picture(Scene::TARGET_WIDTH, Scene::TARGET_HEIGHT, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  constexpr D3D11_DEPTH_STENCIL_VIEW_DESC DRAWN_TO = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC READ = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  device->CreateDepthStencilView(s.depth.Get(), &DRAWN_TO, s.depth_view.GetAddressOf());
  device->CreateShaderResourceView(s.depth.Get(), &READ, s.depth_read.GetAddressOf());
  if (const HRESULT result = device->CreateComputeShader(__aa_dlaa_prepare.data(), __aa_dlaa_prepare.size(), nullptr, s.hand_over.GetAddressOf()); FAILED(result)) {
    GpuStop("the add-on's aa_dlaa_prepare", result);
  }
  constexpr D3D11_DEPTH_STENCIL_DESC KEPT = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  device->CreateDepthStencilState(&KEPT, s.depth_kept.GetAddressOf());
  constexpr D3D11_RASTERIZER_DESC TWO_SIDED = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  device->CreateRasterizerState(&TWO_SIDED, s.two_sided.GetAddressOf());
  return s;
}

using MotionTargets = std::array<ComPtr<ID3D11Texture2D>, 2>;

// One frame's state for a draw of `things`.
static void BindThings(const Scene& s, const Things& things, bool motion) {
  constexpr std::array<UINT, 3> STRIDES = {12, 16, 16};
  constexpr std::array<UINT, 3> OFFSETS = {};
  constexpr D3D11_VIEWPORT VIEWPORT = {.Width = Scene::WIDTH, .Height = Scene::HEIGHT, .MaxDepth = 1.f};
  const auto& kind = s.kinds[things.kind];
  const std::array<ID3D11Buffer*, 3> buffers = {s.corners.Get(), s.places.Get(), s.before_places.Get()};
  const std::array<ID3D11Buffer*, 2> cameras = {s.camera.Get(), s.before_camera.Get()};
  context->RSSetViewports(1, &VIEWPORT);
  context->RSSetState(s.two_sided.Get());
  context->IASetPrimitiveTopology(things.strip ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->IASetVertexBuffers(0, motion ? 3 : 2, buffers.data(), STRIDES.data(), OFFSETS.data());
  context->IASetIndexBuffer(s.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  context->IASetInputLayout(motion ? kind.motion_layout.Get() : kind.layout.Get());
  context->VSSetShader(motion ? kind.motion_vertex.Get() : kind.vertex.Get(), nullptr, 0);
  context->PSSetShader(motion ? kind.motion_pixel.Get() : kind.pixel.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, motion ? 2 : 1, cameras.data());
  context->PSSetConstantBuffers(0, motion ? 2 : 1, cameras.data());
}

static void SetPlaces(ID3D11Buffer* buffer, std::vector<Float4> places) {
  places.resize(MOST_PLACES);
  context->UpdateSubresource(buffer, 0, nullptr, places.data(), 0, 0);
}

// The "add-on's" motion pass over the depth its game left.
static MotionTargets DrawMotion(const Scene& s, int frame, Fault fault) {
  MotionTargets made = {Picture(Scene::TARGET_WIDTH, Scene::TARGET_HEIGHT, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE),
                        Picture(Scene::TARGET_WIDTH, Scene::TARGET_HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE)};
  std::array<ComPtr<ID3D11RenderTargetView>, 2> views;
  constexpr std::array<float, 4> NOTHING = {};
  context->ClearState();
  for (size_t index = 0; index < made.size(); ++index) {
    device->CreateRenderTargetView(made[index].Get(), nullptr, views[index].GetAddressOf());
    context->ClearRenderTargetView(views[index].Get(), NOTHING.data());
  }
  if (fault == Fault::NOTHING) return made;
  const auto camera = CameraAt(frame);
  const auto before_camera = CameraAt((fault == Fault::OTHER_CAMERA) ? frame - 2 : frame - 1);
  context->UpdateSubresource(s.camera.Get(), 0, nullptr, camera.data(), 0, 0);
  context->UpdateSubresource(s.before_camera.Get(), 0, nullptr, before_camera.data(), 0, 0);
  for (const auto& things : ThingsAt(frame)) {
    if (!things.moves || (fault == Fault::ONE_LEFT_OUT && things.kind == 2)) continue;
    auto before = things.before_places;
    if (fault == Fault::NEIGHBOUR) std::ranges::rotate(before, before.begin() + 1);
    if (fault == Fault::TURNED) {
      for (size_t index = 0; index < before.size(); ++index) {
        before[index].x = (2.f * things.places[index].x) - before[index].x;
        before[index].y = (2.f * things.places[index].y) - before[index].y;
      }
    }
    SetPlaces(s.places.Get(), things.places);
    SetPlaces(s.before_places.Get(), before);
    BindThings(s, things, true);
    const std::array<ID3D11RenderTargetView*, 2> targets = {views[0].Get(), views[1].Get()};
    context->OMSetRenderTargets(2, targets.data(), s.depth_view.Get());
    context->OMSetDepthStencilState(s.depth_kept.Get(), 0);
    context->DrawIndexedInstanced(things.index_count, static_cast<UINT>(things.places.size()), things.first_index, 0, 0);
  }
  context->ClearState();
  return made;
}

// The "game's" frame as the dump sees it: each write and draw told of as ReShade's events would.
static void DrawFrame(const Scene& s, int frame) {
  namespace dumped = dump::internal;
  const auto written = [](ID3D11Resource* resource) { dumped::NoteWritten({reinterpret_cast<uintptr_t>(resource)}); };
  constexpr std::array<float, 4> CLEAR = {};
  context->ClearState();
  for (size_t index = 0; index < s.targets.size(); ++index) {
    context->ClearRenderTargetView(s.targets[index].Get(), CLEAR.data());
    written(s.pictures[index].Get());
  }
  context->ClearDepthStencilView(s.depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  written(s.depth.Get());
  const auto camera = CameraAt(frame);
  context->UpdateSubresource(s.camera.Get(), 0, nullptr, camera.data(), 0, 0);
  written(s.camera.Get());
  for (const auto& things : ThingsAt(frame)) {
    SetPlaces(s.places.Get(), things.places);
    written(s.places.Get());
    BindThings(s, things, false);
    const std::array<ID3D11RenderTargetView*, 3> targets = {s.targets[0].Get(), s.targets[1].Get(), s.targets[2].Get()};
    context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), s.depth_view.Get());
    if (dumped::tracking.load()) {
      {
        const std::unique_lock lock(dumped::state.mutex);
        dumped::state.draw = std::format(R"({{"kind":"indexed","index_count":{},"instance_count":{},"first_index":{},"vertex_offset":0,"first_instance":0}})", things.index_count,
                                         things.places.size(), things.first_index);
      }
      dumped::DrawEvent(context.Get(), "draw");
    }
    context->DrawIndexedInstanced(things.index_count, static_cast<UINT>(things.places.size()), things.first_index, 0, 0);
  }
  const MotionTargets motion = DrawMotion(s, frame, Fault::NONE);
  {
    const dump::Pass pass(context.Get(), "ao.draw");
    dump::Resource(context.Get(), "ao.depth", s.depth.Get());
    dump::Resource(context.Get(), "ao.drawn_motion", motion[0].Get());
    dump::Resource(context.Get(), "ao.drawn_depth", motion[1].Get());
  }
  // What the upscaler gets, made and told as anti_aliasing.hpp does it: aa_dlaa_prepare's own bytes, its own cameras. The right half of what moves is
  // as of draws the add-on drew again (motion.hlsli MotionTexel), the left half as of the game's own.
  auto drawn_depth = ReadPicture<float>(motion[1].Get());
  std::vector<std::array<uint32_t, 2>> texels(drawn_depth.size());
  const auto drawn_motion = ReadPicture<DirectX::XMFLOAT2>(motion[0].Get());
  for (size_t at = 0; at < texels.size(); ++at) {
    if (drawn_depth[at] == 0.f || at % Scene::TARGET_WIDTH < Scene::WIDTH / 2) continue;
    texels[at] = {DirectX::PackedVector::XMConvertFloatToHalf(drawn_motion[at].x) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(drawn_motion[at].y)} << 16),
                  std::bit_cast<uint32_t>(std::exchange(drawn_depth[at], 0.f))};
  }
  constexpr UINT READ = D3D11_BIND_SHADER_RESOURCE;
  const auto handed = Picture(Scene::TARGET_WIDTH, Scene::TARGET_HEIGHT, s.handed_format, READ | D3D11_BIND_UNORDERED_ACCESS);
  const std::array<ComPtr<ID3D11Texture2D>, 3> own = {Picture(Scene::TARGET_WIDTH, Scene::TARGET_HEIGHT, DXGI_FORMAT_R32G32_UINT, READ, texels.data(), Scene::TARGET_WIDTH * 8), motion[0],
                                                      Picture(Scene::TARGET_WIDTH, Scene::TARGET_HEIGHT, DXGI_FORMAT_R32_FLOAT, READ, drawn_depth.data(), Scene::TARGET_WIDTH * 4)};
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> own_views;
  for (size_t index = 0; index < own.size(); ++index) device->CreateShaderResourceView(own[index].Get(), nullptr, own_views[index].GetAddressOf());
  ComPtr<ID3D11UnorderedAccessView> handed_view;
  device->CreateUnorderedAccessView(handed.Get(), nullptr, handed_view.GetAddressOf());
  namespace upscaling = twattila::anti_aliasing::internal;
  const auto camera_of = [](int of) {
    const auto plain = CameraAt(of, false);
    const auto jittered = CameraAt(of);
    upscaling::Camera made = {.position = {plain[0], plain[1], plain[2]}, .jitter_clip = {jittered[(5 * 4) + 2], jittered[(6 * 4) + 2]}, .valid = true};
    std::copy_n(plain.begin() + (9 * 4), 16, made.view_projection.begin());
    return made;
  };
  const upscaling::ShaderSettings settings = {.metrics = upscaling::Metrics(Scene::WIDTH, Scene::HEIGHT)};
  const upscaling::TaaConstants cameras = {.cameras = upscaling::CamerasFromEye(camera_of(frame), camera_of(frame - 1)), .reset = 0.f};
  std::array<ComPtr<ID3D11Buffer>, 2> constants;
  const std::array<std::pair<const void*, UINT>, 2> values = {{{&settings, static_cast<UINT>(sizeof(settings))}, {&cameras, static_cast<UINT>(sizeof(cameras))}}};
  for (size_t index = 0; index < constants.size(); ++index) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = values[index].second, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {values[index].first, 0, 0};
    if (const HRESULT result = device->CreateBuffer(&desc, &initial, constants[index].GetAddressOf()); FAILED(result)) GpuStop("aa_dlaa_prepare's constants", result);
  }
  const std::array<ID3D11Buffer*, 2> buffers = {constants[0].Get(), constants[1].Get()};
  const std::array<ID3D11ShaderResourceView*, 5> inputs = {nullptr, s.depth_read.Get(), own_views[0].Get(), own_views[1].Get(), own_views[2].Get()};
  context->ClearState();
  context->CSSetShader(s.hand_over.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  context->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
  context->CSSetUnorderedAccessViews(2, 1, handed_view.GetAddressOf(), nullptr);
  context->Dispatch((Scene::WIDTH + 7) / 8, (Scene::HEIGHT + 7) / 8, 1);
  context->ClearState();
  const dump::Pass pass(context.Get(), "aa.motion");
  dump::Resource(context.Get(), "aa.motion", handed.Get());
  dump::Resource(context.Get(), "aa.redrawn", own_views[0].Get());
  dump::Resource(context.Get(), "aa.drawn_motion", own_views[1].Get());
  dump::Resource(context.Get(), "aa.drawn_depth", own_views[2].Get());
}

#include "./plants.hpp"

static bool SelfTest(const fs::path& folder) {
  namespace dumped = dump::internal;
  std::error_code ignored;
  Scene scene = MakeScene();
  // Two frames of the dump's own from `from` on, into <folder>\<label>: the later one's number.
  const auto record = [&](const char* label, int from) {
    fs::remove_all(folder / label, ignored);
    {
      const std::unique_lock lock(dumped::state.mutex);
      dumped::Arm(std::format("2 {} draws", label));
    }
    std::vector<int> recorded;
    for (int frame = from; frame < from + 3; ++frame) {
      dumped::Present(context.Get());
      if (dumped::tracking.load()) recorded.push_back(frame);
      DrawFrame(scene, frame);
    }
    for (int present = 0; present < 3; ++present) dumped::Present(context.Get());
    CHECK(recorded.size() == 2);
    return recorded.empty() ? 0 : recorded.back();
  };
  dumped::Start(folder);
  const int last = record("pair", 10);
  still_camera = true;
  scene.handed_format = DXGI_FORMAT_R16G16_FLOAT;
  record("still", 20);
  still_camera = false;
  CHECK(dumped::Stop(60000));
  const auto folders_of = [&](const char* label) {
    std::vector<fs::path> folders;
    for (const auto& entry : fs::directory_iterator(folder / label, ignored)) folders.push_back(entry.path());
    std::ranges::sort(folders, {}, [](const fs::path& path) { return std::stoull(path.filename().string().substr(6)); });
    CHECK(folders.size() == 2);
    return folders;
  };
  const auto folders = folders_of("pair");
  const auto still_folders = folders_of("still");
  if (failures != 0) return false;
  std::array<Frame, 2> frames;
  Judged judged;
  if (!Load(folders[0], &frames[0]) || !Load(folders[1], &frames[1]) || !Prepare(&frames[0], &frames[1], &judged)) return false;
  const auto& [a, b, pairs, truth] = judged;
  const std::set<uint32_t> posts = {scene.kinds[4].hash};

  // A dump without `names` in its events.
  const auto without = [](Frame frame, const std::string& names) {
    for (auto& event : frame.manifest["events"]) {
      std::vector<std::string> gone;
      for (const auto& [name, copy] : event["before"].items()) {
        if (name.starts_with(names)) gone.push_back(name);
      }
      for (const auto& name : gone) event["before"].erase(name);
    }
    return frame;
  };
  // An older recorder's dump, the ambient light's targets alone: the recorded motion is right: PASS, and the truth is the scene's own motion.
  const auto recorded_motion = Recorded(without(frames[1], "aa."), b);
  CHECK(recorded_motion.has_value());
  if (!recorded_motion) return false;
  const Verdict good = Judge(a, b, pairs, truth, *recorded_motion, posts, true);
  PrintVerdict("the recorded motion", good);
  CHECK(good.failed.empty() && !recorded_motion->finished);
  CHECK(Judge(a, b, pairs, truth, *recorded_motion, {}, false).failed == (std::set<std::string>{"G4", std::format("G4 {:08X}", scene.kinds[4].hash)}));
  CHECK(good.largest_known_error <= 0.02);
  size_t moving = 0;
  for (const size_t kind : {1, 2, 3, 5}) {
    const auto found = good.shaders.find(scene.kinds[kind].hash);
    CHECK(found != good.shaders.end() && found->second.moving >= 500 && found->second.not_judged <= 10);
    moving += (found == good.shaders.end()) ? 0 : found->second.moving;
  }
  // The posts 0.3 m apart are nobody's for sure; the rest is, the grass and the boxes by their order.
  CHECK(pairs.several == 10 && pairs.alone == 0 && pairs.sure == 413 && pairs.ordered == 340);
  // In batches as a battle's: the same truth.
  {
    const size_t whole = std::exchange(batch_places, 1500);
    const Truth parts = DrawTruth(a, b, pairs);
    batch_places = whole;
    CHECK(std::memcmp(parts.motion.data(), truth.motion.data(), truth.motion.size() * sizeof(Float4)) == 0 && parts.instance == truth.instance && parts.word == truth.word);
  }
  CHECK(a.left_out == 0 && b.left_out == 0 && moving > 20000);
  CHECK(HandedOver(frames, judged, scene));
  CHECK(!Recorded(without(without(frames[1], "aa."), "ao."), b).has_value());  // no event: nothing to judge, no crash
  {
    Frame lost = frames[1];
    for (auto& event : lost.manifest["events"]) {
      if (event["before"].contains("aa.motion")) event["before"]["aa.motion"] = -1;
    }
    CHECK(!Recorded(lost, b).has_value());  // named, but the recorder had no memory for it
  }
  {
    std::array<Frame, 2> still_frames;
    Judged still;
    if (!Load(still_folders[0], &still_frames[0]) || !Load(still_folders[1], &still_frames[1]) || !Prepare(&still_frames[0], &still_frames[1], &still)) return false;
    CHECK(StillCamera(still_frames[1], still, scene));
  }

  CHECK(Crowds());
  CHECK(MotionPlants(judged, *recorded_motion, scene));
  {
    // The grass in another order, as after a culling: nobody's for sure, and named.
    Shot mixed;
    CHECK(Take(&frames[0], &mixed));
    const auto grass = std::ranges::find(mixed.draws, scene.kinds[5].hash, &Draw::shader);
    CHECK(grass != mixed.draws.end());
    if (grass == mixed.draws.end()) return false;
    std::vector<size_t> order(grass->instances);
    for (size_t index = 0; index < order.size(); ++index) order[index] = index;
    std::shuffle(order.begin(), order.end(), std::mt19937(5));
    const std::vector<Float4> own(mixed.clip.begin() + static_cast<ptrdiff_t>(grass->first), mixed.clip.begin() + static_cast<ptrdiff_t>(grass->first + (grass->vertices * grass->instances)));
    for (size_t index = 0; index < order.size(); ++index) {
      std::copy_n(own.begin() + static_cast<ptrdiff_t>(order[index] * grass->vertices), grass->vertices, mixed.clip.begin() + static_cast<ptrdiff_t>(grass->first + (index * grass->vertices)));
    }
    const Pairs other = Pair(mixed, b, *Reach(mixed, b));
    const Verdict verdict = Judge(mixed, b, other, DrawTruth(mixed, b, other), *recorded_motion, posts, false);
    PrintVerdict("CONTROL the grass in another order", verdict);
    CHECK(verdict.failed.contains(std::format("G4 {:08X}", scene.kinds[5].hash)) && !verdict.failed.contains("G1"));
  }

  // CONTROLS, on the depth of the frame judged (the scene went on after it). First the motion pass without a fault: as recorded.
  DrawFrame(scene, last);
  {
    const MotionTargets targets = DrawMotion(scene, last, Fault::NONE);
    const Verdict verdict = Judge(a, b, pairs, truth, Resolve(b, {nullptr, targets[0].Get(), targets[1].Get()}), posts, false);
    PrintVerdict("the motion drawn again without a fault", verdict);
    CHECK(verdict.failed.empty() && verdict.largest_known_error == good.largest_known_error);
  }
  struct Control {
    const char* what;
    Fault fault;
    std::string bar;
  };
  const std::vector<Control> controls = {
      {"the camera's motion alone", Fault::NOTHING, "G3"},
      {"the motion turned round", Fault::TURNED, "G1"},
      {"the neighbour's earlier place", Fault::NEIGHBOUR, "G1"},
      {"the strip's motion left out", Fault::ONE_LEFT_OUT, std::format("G3 {:08X}", scene.kinds[2].hash)},
      {"the camera of two frames ago", Fault::OTHER_CAMERA, "G1"},
  };
  for (const auto& control : controls) {
    const MotionTargets targets = DrawMotion(scene, last, control.fault);
    const Verdict verdict = Judge(a, b, pairs, truth, Resolve(b, {nullptr, targets[0].Get(), targets[1].Get()}), posts, false);
    PrintVerdict(std::string("CONTROL ") + control.what, verdict);
    CHECK(verdict.failed.contains(control.bar));
    if (control.fault == Fault::ONE_LEFT_OUT) {
      CHECK(verdict.failed.size() == 2);  // that one alone
      CHECK(Judge(a, b, pairs, truth, Resolve(b, {nullptr, targets[0].Get(), targets[1].Get()}), {scene.kinds[2].hash, scene.kinds[4].hash}, false).failed.empty());
    }
  }
  // A finished motion: the truth itself passes, no motion at all does not.
  Given finished = {.motion = truth.motion, .finished = true};
  for (size_t at = 0; at < finished.motion.size(); ++at) {
    finished.motion[at].z = 0.f;
    if (b.depth[at] < 1.f) continue;
    const auto sky = SkyMotion(a, b, static_cast<UINT>(at % b.width), static_cast<UINT>(at / b.width));
    finished.motion[at] = {static_cast<float>(sky[0]), static_cast<float>(sky[1]), 0.f, 0.f};
  }
  CHECK(Judge(a, b, pairs, truth, finished, posts, false).failed.empty());
  std::ranges::fill(finished.motion, Float4{});
  const Verdict still = Judge(a, b, pairs, truth, finished, posts, false);
  PrintVerdict("CONTROL a finished motion of a camera that stood still", still);
  CHECK(still.failed.contains("G2"));
  // Judged again after a change to a frame's record.
  const auto again = [&](const char* what, Frame* first, Frame* second) {
    Judged other;
    std::set<std::string> failed = {"not judged"};
    if (Prepare(first, second, &other)) {
      if (const auto given = Recorded(*second, other.b)) {
        const Verdict verdict = Judge(other.a, other.b, other.pairs, other.truth, *given, posts, false);
        PrintVerdict(std::string("CONTROL ") + what, verdict);
        failed = verdict.failed;
      }
    }
    return failed;
  };
  {
    Frame first;
    Frame second;
    CHECK(Load(folders[1], &first) && Load(folders[1], &second));
    CHECK(again("the same frame given twice", &first, &second).contains("G1"));
  }
  {
    // Every draw's instances from the draw before: a record that lost the writes in between.
    Frame first;
    Frame second;
    CHECK(Load(folders[0], &first) && Load(folders[1], &second));
    const std::string id = std::format("{:#x}", reinterpret_cast<uintptr_t>(scene.places.Get()));
    std::vector<size_t> copies;
    for (size_t copy = 0; copy < second.copies.size(); ++copy) {
      if (second.copies[copy].id == id) copies.push_back(copy);
    }
    CHECK(copies.size() >= 6);
    for (size_t index = std::min(copies.size(), size_t{6}); index-- > 1;) second.copies[copies[index]].subresources = second.copies[copies[index - 1]].subresources;
    CHECK(again("each draw with the instances of the one before", &first, &second).contains("G4"));
  }
  {
    // The ground's draw lost: its pixels are nobody's.
    Frame first;
    Frame second;
    CHECK(Load(folders[0], &first) && Load(folders[1], &second));
    second.manifest["events"][0]["name"] = "left out";
    CHECK(again("the ground's draw lost", &first, &second).contains("G4"));
  }
  return failures == 0;
}

}  // namespace judge

int main(int argc, char** argv) try {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  const auto option = [&](const char* name) -> std::string {
    const auto found = std::ranges::find(arguments, name);
    return (found == arguments.end() || found + 1 == arguments.end()) ? std::string() : *(found + 1);
  };
  if (arguments.size() == 1 && arguments[0] == "--crowds") return judge::Crowds() ? 0 : 1;
  const bool self_test = arguments.size() >= 4 && arguments[0] == "--self-test";
  if (!self_test && (arguments.size() < 5 || arguments[0] != "--judge")) {
    std::printf("game_draws.exe --self-test <source> <twattila> <work> | --judge <frame N> <frame N + 1> <source> <twattila> [...]\n");
    return 2;
  }
  for (size_t index = 5; !self_test && index < arguments.size(); index += 2) {
    constexpr std::array<std::string_view, 4> OPTIONS = {"--motion", "--allow", "--truth", "--speed"};
    if (std::ranges::find(OPTIONS, arguments[index]) != OPTIONS.end() && index + 1 < arguments.size()) continue;
    std::printf("%s: not an option, or without its value\n", arguments[index].c_str());
    return 2;
  }
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::printf("no D3D11 device\n");
    return 2;
  }
  judge::source_folder = arguments[self_test ? 1 : 3];
  judge::twattila_folder = arguments[self_test ? 2 : 4];
  if (self_test) {
    const bool passed = judge::SelfTest(arguments[3]);
    std::printf("TW GAME DRAWS self test: %s (%d failures, %.1f GB at most)\n", (passed ? "PASS" : "FAILED"), failures, tw_test::PrivateGb(true));
    return passed ? 0 : 1;
  }
  if (const auto speed = option("--speed"); !speed.empty()) judge::most_speed = std::stod(speed);
  std::set<uint32_t> allowed;
  for (std::string list = option("--allow"); !list.empty();) {
    const size_t comma = list.find(',');
    const std::string name = list.substr(0, comma);
    if (name.size() != 8 || name.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) {
      std::printf("--allow %s: not a shader's name (eight hexadecimal digits)\n", name.c_str());
      return 2;
    }
    allowed.insert(static_cast<uint32_t>(std::stoul(name, nullptr, 16)));
    list = (comma == std::string::npos) ? std::string() : list.substr(comma + 1);
  }
  Frame first;
  Frame second;
  judge::Judged judged;
  if (!judge::Load(arguments[1], &first) || !judge::Load(arguments[2], &second)) return 1;
  if (first.manifest["present"].get<uint64_t>() + 1 != second.manifest["present"].get<uint64_t>()) {
    std::printf("the two frames are not one after the other\n");
    return 1;
  }
  if (option("--motion").empty() && judge::MotionEvent(second) == nullptr) {
    std::printf("%s holds no motion: no event with \"aa.motion\" (what the upscaler got: the recorder writes it from e447d67b2 on, in a frame DLSS ran in) and none with \"ao.drawn_depth\" or "
                "\"ao.redrawn\": give one with --motion\n", arguments[2].c_str());
    return 1;
  }
  if (!judge::Prepare(&first, &second, &judged)) return 1;
  const auto& b = judged.b;
  if (const auto path = option("--truth"); !path.empty()) {
    std::vector<judge::Float4> out(judged.truth.word.size());
    for (size_t at = 0; at < out.size(); ++at) {
      const bool there = judged.truth.instance[at] != 0;
      out[at] = there ? judge::Float4{judged.truth.motion[at].x, judged.truth.motion[at].y, judged.truth.place[at].y, judged.truth.word[at]} : judge::Float4{};
    }
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size() * sizeof(out[0])));
  }
  std::optional<judge::Given> given;
  if (const auto path = option("--motion"); !path.empty()) {
    const auto bytes = ReadFile(path);
    const size_t texels = size_t{b.width} * b.height;
    if (bytes.size() != texels * 8) {
      std::printf("%s is %zu bytes, %u x %u pixels of two floats are %zu\n", path.c_str(), bytes.size(), b.width, b.height, texels * 8);
      return 1;
    }
    given = judge::Given{.motion = std::vector<judge::Float4>(texels), .finished = true};
    for (size_t at = 0; at < texels; ++at) std::memcpy(&given->motion[at], &bytes[at * 8], 8);
    if (const auto words = judge::Recorded(second, b)) {
      for (size_t at = 0; at < texels; ++at) given->motion[at].z = words->motion[at].z;
    }
  } else {
    given = judge::Recorded(second, b);
  }
  for (const uint32_t shader : allowed) {
    if (std::ranges::find(judged.pairs.shaders, shader) != judged.pairs.shaders.end() || b.not_run.contains(shader) || judged.a.not_run.contains(shader)) continue;
    std::printf("--allow %08X: no draw of this frame, nothing let go by it\n", shader);
  }
  if (!given) {
    std::printf("the frame's motion can not be read: give one with --motion\n");
    return 1;
  }
  std::printf("judged: %s\n", !option("--motion").empty() ? "the finished motion of --motion" : (given->finished ? "what the upscaler got (aa.motion)"
                                                                                                     : "what the ambient light had of things that move; the camera's part is this test's own"));
  const judge::Verdict verdict = judge::Judge(judged.a, b, judged.pairs, judged.truth, *given, allowed, true);
  judge::PrintVerdict("TW GAME DRAWS", verdict);
  std::printf("%.1f GB at most\n", tw_test::PrivateGb(true));
  return verdict.failed.empty() ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("TW GAME DRAWS: no verdict, %s\n", error.what());
  return 2;
}
