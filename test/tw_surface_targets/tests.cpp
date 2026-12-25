/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// While rays are traced every opaque draw writes its own view depth beside the game's targets (surface_targets.hpp, dxbc.hpp
// AddSurfaceTargets, object_motion.hpp): nothing of the game's may change by it, and it must be there.
//   surface_targets.exe --patch <folder with .cso files>...   every listed shader patched and made on the card
//   surface_targets.exe --binding                             when the targets are bound and when they are not, on a small depth
//   surface_targets.exe --frame <"draws" frame> [--rounds <n>] [--places <file>] [--least <percent>] [--again]
// Exit 0: every bar holds; 1: one fails; 2: arguments, files, the device.
// --frame: a recorded frame (pass_dump.hpp "draws"; test\tw_d3d11_replay\replay_draws.hpp makes its draws again) four times: as the game drew
// it; with the moving draws' patches alone; with all of the add-on's code (the shaders and blend states changed as it changes them at their
// creation, the events and draw hooks in their order, a reader in the middle every 300 draws); and with that but a planted fault. The
// draw a pixel shows is known without the add-on: the last one after which the depth there was another.
// The bars, written before the first run:
//   S1  the game's targets of the listed draws and its depth, after the last draw of the G-buffer and after the last listed one, and every
//       target the frame made, at its end: bit for bit as without us; as many of the recording's own pictures met.
//   S2  the draw's own view depth is there on 98 % (--least) of the pixels with a depth; the rest is named by its shaders.
//   S3  it is the pixel's view depth: 99.9 % within one step of the 24-bit depth + the game's own float32 sums (8 x 2^-24 x (the eye's
//       largest coordinate + the view depth), of the depth x distance / near plane: about 1 m at 1 km, so this bar finds a wrong value, not
//       the precision past some 100 m; there 1 / view depth is straight inside a triangle); below 0 on plants (surface_targets.hpp PLANTS) and nowhere else (99.99 %).
//   S4  no moving draw's pixel loses its motion: word, view depth and motion are those with the moving draws alone, but where what stands was
//       drawn over it later at the same depth.
//   S5  nothing of ours is bound after the frame's present.
//   S6  the drawn triangle's normal (dxbc.hpp FACE_TARGET) is there on 99.99 % of the pixels with a view depth of their own, looks to the
//       camera, a card's mark stands on cards alone, and where a pixel and its four neighbours lie on one plane it is that plane's: at most
//       5 % more than half a degree off. A kind of draw that is wrong throughout is a small part of the picture, so each kind's shaders are
//       asked alone, in two ways. Where the four neighbours have the pixel's own normal within a quarter of a degree (a whole facet) that is
//       the plane's: at most 5 % off (stairs whose steps are .8 to 1.25 pixels high are off with right normals). And where the diagonal
//       neighbours lie on the plane too (nine pixels), whatever the normals say: at most a quarter off. Five pixels alone are no question to a
//       shader: triangles of 1 to 3 pixels lie on one plane by chance, half of their right normals and more are off there. The shipped places'
//       pass (rt_positions_eye) hands each on where the place is the draw's own, else 0 (99.99 %).
//   Planted: the moving draws alone must fail S2; a pair from before a reader's pass bound again must fail S2 or S4 (told where the
//   frame has such a pass: --rounds 2 with a sea); the rows of a camera that has turned one degree must be more than half a degree off on
//   more than half of S6's planes; each kind's normals mirrored, all of them and every second pixel's, must fail its S6; places without the
//   draws' words must hand on none.
#define main replay_main
#include "test/tw_d3d11_replay/replay.cpp"
#undef main

#include <bit>
#include <numeric>
#include <set>
#include <unordered_map>

#include "src/games/twattila/object_motion.hpp"

#include <embed/shaders.h>

#include "test/no_dialogs.hpp"

extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}

namespace surface_test {

namespace om = twattila::object_motion;
namespace surface = twattila::drawn_surface;
namespace dxbc = twattila::dxbc;
using om::MotionKind;

constexpr bool ATTILA64 = true;
// The add-on's own table (run.ps1 cuts it out of addon.cpp).
#include "motion_rows.inc"

static mock::Device mock_device;
static mock::CommandList commands;

static void Check(bool good, const std::string& name, const std::string& detail = {}) {
  std::printf("%s %s%s%s\n", (good ? "PASS" : "FAIL"), name.c_str(), (detail.empty() ? "" : ": "), detail.c_str());
  failures += (good ? 0 : 1);
}

static bool OpenDevice() {
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    return false;
  }
  mock_device.native = device;
  commands.owner = &mock_device;
  commands.native = context;
  return true;
}

// ---------------------------------------------------------------------------------------------------------------- shaders

static uint32_t Crc(std::span<const uint8_t> code) { return renodx::utils::hash::ComputeCRC32(code.data(), code.size()); }

// A recording has a shader as the card got it. The grass's came with the render scale's and the grass fade's patches on them, its vertex
// shader is the add-on's own: the game's hash of each, as the add-on knows them in the game (view_share.hpp OriginalHash).
constexpr std::array<std::array<uint32_t, 2>, 3> GRASS_RECORDED = {{{0x566515F4, 0x125A0DD5}, {0xB0E1E7DF, 0x7B0FF908}, {0x4D005864, 0x01FA9CDE}}};

static uint32_t GameHash(std::span<const uint8_t> code) {
  const uint32_t hash = Crc(code);
  const auto grass = std::ranges::find(GRASS_RECORDED, hash, [](const auto& pair) { return pair[0]; });
  return grass != GRASS_RECORDED.end() ? (*grass)[1] : hash;
}

static int PatchAll(std::span<const std::string> folders) {
  std::map<uint32_t, std::vector<uint8_t>> codes;
  for (const auto& folder : folders) {
    for (const auto& entry : fs::directory_iterator(folder)) {
      const std::string name = entry.path().filename().string();
      if (name.size() < 10 || name.find(".ps_") == std::string::npos) continue;
      const auto hash = static_cast<uint32_t>(std::stoul(name.substr(2, 8), nullptr, 16));
      if (surface::Listed(hash) && !codes.contains(hash)) codes[hash] = ReadFile(entry.path());
    }
  }
  std::string missing;
  for (const uint32_t hash : surface::SHADERS) {
    if (!codes.contains(hash)) missing += std::format(" {:08X}", hash);
  }
  Check(missing.empty(), "every listed shader is in the folders", std::format("{} of {}{}", codes.size(), surface::SHADERS.size(), missing));
  std::string refused;
  std::string not_made;
  std::string moved_refused;
  size_t own_depth = 0;
  size_t marked = 0;
  size_t wrong = 0;
  for (const auto& [hash, code] : codes) {
    ComPtr<ID3D11PixelShader> shader;
    const auto patched = dxbc::AddSurfaceTargets(code, surface::Plant(hash), surface::FaceMark(hash));
    if (patched.empty()) {
      refused += std::format(" {:08X}", hash);
      continue;
    }
    if (FAILED(device->CreatePixelShader(patched.data(), patched.size(), nullptr, shader.GetAddressOf()))) not_made += std::format(" {:08X}", hash);
    ComPtr<ID3DBlob> text;
    D3DDisassemble(patched.data(), patched.size(), 0, nullptr, text.GetAddressOf());
    const std::string_view lines = (text ? std::string_view(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize()) : std::string_view());
    const auto count = [&](std::string_view what) {
      size_t found = 0;
      for (size_t at = lines.find(what); at != std::string_view::npos; at = lines.find(what, at + 1)) ++found;
      return found;
    };
    // The register the view depth comes from, negated on plants alone; each written once.
    const bool minus = count("mov o7.y, -r") == 1;
    const bool own = count("mov oDepth, r") == 1;
    own_depth += (own ? 1u : 0u);
    marked += (minus ? 1u : 0u);
    wrong += (count("o7.y,") != 1 || count("o7.x,") != 1 || count("o5.x,") != 1 || minus != surface::Plant(hash)
                      || count("CB11[3]") != (surface::FaceMark(hash) == 0 ? 1 : 0) ? 1u : 0u);
    // What a moving draw of it gets is made of the code as it came; one with a depth of its own is refused there, as before.
    if (dxbc::AddMotionTargets(code, 15, true, surface::Plant(hash)).empty() != own) moved_refused += std::format(" {:08X}", hash);
    if (!dxbc::AddMotionTargets(patched, 15, true).empty()) ++wrong;
  }
  Check(refused.empty(), "every one is patched", "refused:" + refused);
  Check(not_made.empty(), "the card's driver makes every patched one", "not made:" + not_made);
  Check(wrong == 0 && marked == surface::PLANTS.size() && own_depth == 4, "the word, the view depth and the normal once each, below 0 on plants alone",
        std::format("{} wrong, {} of {} plants marked, {} with a depth of their own", wrong, marked, surface::PLANTS.size(), own_depth));
  Check(moved_refused.empty(), "a moving draw's patch takes every one as it came but the four with a depth of their own", "other:" + moved_refused);
  return failures;
}

// ------------------------------------------------------------------------------------------------------------------- host

// The view-projection rows of the camera constants (camera_VS_PS c9-c12), the main view's by most draws; the constants of the draw
// that is being made.
using Rows = std::array<float, 16>;
static Rows main_rows = {};
static std::optional<Rows> draw_rows;
static float draw_time = 0.f;
static uint64_t frame_number = 100;
static std::array<UINT, 2> render_size = {};

static std::array<double, 3> Eye(const Rows& rows) {
  // Where the clip x, y and w are 0.
  const auto cross = [](const float* a, const float* b) {
    return std::array<double, 3>{(double{a[1]} * b[2]) - (double{a[2]} * b[1]), (double{a[2]} * b[0]) - (double{a[0]} * b[2]), (double{a[0]} * b[1]) - (double{a[1]} * b[0])};
  };
  const float* x = &rows[0];
  const float* y = &rows[4];
  const float* w = &rows[12];
  const auto yw = cross(y, w);
  const auto wx = cross(w, x);
  const auto xy = cross(x, y);
  const double determinant = (x[0] * yw[0]) + (x[1] * yw[1]) + (x[2] * yw[2]);
  std::array<double, 3> eye = {};
  for (size_t axis = 0; axis < 3; ++axis) eye[axis] = -((x[3] * yw[axis]) + (y[3] * wx[axis]) + (w[3] * xy[axis])) / determinant;
  return eye;
}

static bool MakeView(ID3D11Buffer*, om::View* view) {
  if (!draw_rows || *draw_rows != main_rows) return false;
  const auto eye = Eye(main_rows);
  *view = {.frame = frame_number,
           .width = render_size[0],
           .height = render_size[1],
           .constants = {.current = main_rows,
                         .previous = main_rows,
                         .times = {draw_time, draw_time, static_cast<float>(render_size[0]), static_cast<float>(render_size[1])},
                         .eye = {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2]), 0.f}}};
  return true;
}

// The rows the draws' places come from, as the add-on's host gives them (anti_aliasing.hpp DrawnRowsFromEye), turned by `rows_turned` about the
// world's x (the planted fault: last frame's rows while the camera turns). Not about the height: level ground keeps its normal then, 1 to 2 %
// of two recorded frames' flat pixels turn by more than half a degree; about x 86 % and more of each of the five.
static double rows_turned = 0.0;

static std::optional<std::array<double, 16>> DrawnRows(ID3D11Buffer*) {
  if (!draw_rows || *draw_rows != main_rows) return std::nullopt;
  const auto eye = Eye(main_rows);
  auto rows = twattila::frame_history::RowsFromEye(main_rows, std::array<float, 3>{static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2])});
  for (size_t row = 0; row < 4; ++row) {
    const double y = rows[(4 * row) + 1];
    const double z = rows[(4 * row) + 2];
    rows[(4 * row) + 1] = (y * std::cos(rows_turned)) - (z * std::sin(rows_turned));
    rows[(4 * row) + 2] = (y * std::sin(rows_turned)) + (z * std::cos(rows_turned));
  }
  return rows;
}

static void StartHost() {
  om::Install({.shaders = MOTION_ROWS,
               .wind_pixel_shader = __motion_wind_past,
               .unit_pixel_shader = __motion_unit_recorded_past,
               .unit_records_compute_shader = __motion_unit_records,
               .capture_pixel_shader = __motion_capture_past,
               .past_compute_shader = __motion_past,
               .sea_pixels_shader = __motion_sea_pixels,
               .drawn_rows = DrawnRows},
              &MakeView);
  om::internal::active.store(true);
  om::internal::drawn_depth_format.store(DXGI_FORMAT_R32G32_FLOAT);
}

static void StopHost() {
  om::internal::active.store(false);
  om::Uninstall();
  context->ClearState();
}

static void NextFrame() {
  ++frame_number;
  twattila::camera_cut::frame_number.store(static_cast<uint32_t>(frame_number));
}

// The targets of `size` made in a frame of their own and cleared at its present, as before any later frame.
static bool MakeTargets(ID3D11Texture2D* scene) {
  D3D11_TEXTURE2D_DESC size = {};
  scene->GetDesc(&size);
  NextFrame();
  {
    const std::unique_lock lock(om::internal::state.mutex);
    if (!om::internal::PrepareContext(context.Get()) || !om::internal::MakeMotionTargets(size, frame_number)) return false;
  }
  om::ClearMotionTargets();
  NextFrame();
  return true;
}

struct Bound {
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  ComPtr<ID3D11DepthStencilView> depth;
  bool operator==(const Bound&) const = default;
  [[nodiscard]] bool Ours() const {
    return std::ranges::any_of(targets, [](const auto& target) {
      const auto view = reinterpret_cast<uint64_t>(target.Get());
      return std::ranges::any_of(om::internal::DRAWN_SLOTS, [&](uint32_t slot) { return om::internal::DrawnTargetView(view, slot); });
    });
  }
};

static Bound Now() {
  Bound bound;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), bound.depth.GetAddressOf());
  for (size_t slot = 0; slot < targets.size(); ++slot) bound.targets[slot].Attach(targets[slot]);
  return bound;
}

static void Bind(const Bound& bound) {
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  for (size_t slot = 0; slot < targets.size(); ++slot) targets[slot] = bound.targets[slot].Get();
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), bound.depth.Get());
}

// The game sets `bound`, and ReShade tells of it.
static void GameBinds(const Bound& bound) {
  Bind(bound);
  std::array<reshade::api::resource_view, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> views = {};
  uint32_t count = 0;
  for (size_t slot = 0; slot < views.size(); ++slot) {
    views[slot] = {reinterpret_cast<uint64_t>(bound.targets[slot].Get())};
    if (views[slot].handle != 0) count = static_cast<uint32_t>(slot) + 1;
  }
  om::internal::OnBindRenderTargets(&commands, count, views.data(), {reinterpret_cast<uint64_t>(bound.depth.Get())});
}

// A listed draw's hook (object_motion.hpp OnStandingDraw, whose shader ReShade's state tells).
static void ListedDraw() {
  if (om::internal::standing_due.load()) om::internal::BindStandingTargets(context.Get());
}

// ---------------------------------------------------------------------------------------------------------------- binding

template <typename Texel>
static std::vector<Texel> ReadTexels(ID3D11Texture2D* texture);
static ComPtr<ID3D11Texture2D> TextureOf(ID3D11View* view);

static int Binding() {
  constexpr UINT SIZE = 64;
  struct Depth {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11DepthStencilView> view;
  };
  const auto make_depth = [] {
    Depth depth;
    constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .SampleDesc = {.Count = 1},
                                           .BindFlags = D3D11_BIND_DEPTH_STENCIL};
    device->CreateTexture2D(&DESC, nullptr, depth.texture.GetAddressOf());
    device->CreateDepthStencilView(depth.texture.Get(), nullptr, depth.view.GetAddressOf());
    return depth;
  };
  const Depth scene = make_depth();
  const Depth second = make_depth();
  constexpr D3D11_TEXTURE2D_DESC COLOR = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                          .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> color;
  Bound game;
  device->CreateTexture2D(&COLOR, nullptr, color.GetAddressOf());
  device->CreateRenderTargetView(color.Get(), nullptr, game.targets[0].GetAddressOf());
  game.depth = scene.view;
  Bound other = game;
  other.depth = second.view;
  StartHost();
  const auto& objects = om::internal::state.objects;
  const auto ours_now = [&] {
    const Bound now = Now();
    Bound rest = now;
    rest.targets[dxbc::FACE_TARGET].Reset();
    rest.targets[dxbc::MOTION_TARGET].Reset();
    rest.targets[dxbc::MOTION_DEPTH_TARGET].Reset();
    ComPtr<ID3D11Buffer> face_rows;
    context->PSGetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, face_rows.GetAddressOf());
    return now.targets[dxbc::FACE_TARGET] == objects.drawn_face_rtv && objects.drawn_face_rtv && face_rows && face_rows == objects.face_rows
           && now.targets[dxbc::MOTION_TARGET] == objects.drawn_motion_rtv && now.targets[dxbc::MOTION_DEPTH_TARGET] == objects.drawn_depth_rtv && objects.drawn_depth_rtv
           && rest == game;
  };
  NextFrame();
  GameBinds(game);
  ListedDraw();
  Check(Now() == game, "no scene depth known yet: nothing bound");
  om::NoteSceneDepth(scene.texture.Get());
  GameBinds(game);
  ListedDraw();
  Check(Now() == game && objects.drawn_depth_rtv, "the frame the targets are made in: nothing bound");
  om::ClearMotionTargets();
  NextFrame();
  GameBinds(game);
  Check(Now() == game, "the game's bind alone: nothing bound before a listed draw");
  ListedDraw();
  Check(ours_now(), "a listed draw: ours at 5 to 7 with the normals' rows, the game's as they were");
  const auto handed = om::Target(context.Get(), frame_number);
  Check(Now() == game && handed.drawn_depth, "a reader in the middle: ours off, the game's as they were");
  ListedDraw();
  Check(ours_now(), "the next listed draw without a bind of the game's: ours again");
  Bound stale = Now();
  om::Target(context.Get(), frame_number);
  Bind(stale);  // a pass that put back what it had found
  ListedDraw();
  Check(ours_now(), "ours put back by another pass: the next listed draw binds today's pair");
  om::Target(context.Get(), frame_number);
  Bind(stale);
  om::Target(context.Get(), frame_number);
  Check(Now() == game, "ours put back by another pass: the next reader takes them off");
  {
    // The sea's pass, as the soldiers', writes the other pair and the two change places: what stands goes on in the new one.
    const std::array<float, 2> stands = {std::bit_cast<float>(std::bit_cast<uint32_t>(.5f) | 0xC0000000u), .25f};
    const std::array<float, 2> moves = {3.f, -2.f};
    const auto all = [](ID3D11View* view, const std::array<float, 2>& value) {
      const auto texels = ReadTexels<std::array<float, 2>>(TextureOf(view).Get());
      return !texels.empty() && std::ranges::all_of(texels, [&](const auto& texel) { return texel == value; });
    };
    const auto pass_waits = [] {
      const std::unique_lock lock(om::internal::state.mutex);
      om::internal::state.objects.sea.waiting = true;
      om::internal::state.objects.sea.frame = frame_number;
    };
    GameBinds(game);
    ListedDraw();
    const Bound before = Now();
    const std::array<float, 4> depth_texel = {stands[0], stands[1], 0.f, 0.f};
    const std::array<float, 4> motion_texel = {moves[0], moves[1], 0.f, 0.f};
    context->ClearRenderTargetView(objects.drawn_depth_rtv.Get(), depth_texel.data());
    context->ClearRenderTargetView(objects.drawn_motion_rtv.Get(), motion_texel.data());
    pass_waits();
    const auto changed = om::Target(context.Get(), frame_number);
    Check(Now() == game && before.targets[dxbc::MOTION_DEPTH_TARGET] != objects.drawn_depth_rtv && before.targets[dxbc::MOTION_TARGET] != objects.drawn_motion_rtv,
          "a reader whose pass changes the pair: ours off, the other pair is today's");
    Check(all(changed.drawn_depth.Get(), stands) && all(changed.drawn_motion.Get(), moves), "every word, view depth and motion is handed on");
    ListedDraw();
    Check(ours_now(), "the next listed draw goes on in the new pair");
    om::Target(context.Get(), frame_number);
    Bind(before);
    ListedDraw();
    Check(ours_now(), "the pair from before the change put back: the next listed draw binds the new one");
    om::Target(context.Get(), frame_number);
    Bind(before);
    pass_waits();
    om::Target(context.Get(), frame_number);
    Check(Now() == game, "the pair from before the change put back: a pass that writes it takes it off first");
  }
  GameBinds(other);
  ListedDraw();
  Check(Now() == other, "a second depth of the scene's size: nothing bound");
  GameBinds(game);
  ListedDraw();
  om::ClearMotionTargets();
  Check(Now() == game, "the present: nothing of ours is left bound");
  NextFrame();
  GameBinds(game);
  ListedDraw();
  om::internal::drawn_depth_format.store(DXGI_FORMAT_R32_FLOAT);  // ray tracing off, at a present
  om::ClearMotionTargets();
  NextFrame();
  GameBinds(game);
  ListedDraw();
  Check(Now() == game, "ray tracing off: nothing bound, nothing left");
  {
    // What a moving draw does in such a frame: the targets are made again without the view depth.
    D3D11_TEXTURE2D_DESC size = {};
    scene.texture->GetDesc(&size);
    const std::unique_lock lock(om::internal::state.mutex);
    Check(om::internal::MakeMotionTargets(size, frame_number), "ray tracing off: a moving draw's targets");
  }
  om::ClearMotionTargets();
  NextFrame();
  om::internal::drawn_depth_format.store(DXGI_FORMAT_R32G32_FLOAT);
  GameBinds(game);
  ListedDraw();
  Check(Now() == game, "on again with a target made again: nothing in that frame");
  om::ClearMotionTargets();
  NextFrame();
  GameBinds(game);
  ListedDraw();
  Check(ours_now(), "and bound in the next");
  {
    // What a traced frame says of the normals' rows (CountFaceRows), the only sign in the game that they were not there.
    constexpr D3D11_BUFFER_DESC CAMERA = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    constexpr D3D11_VIEWPORT VIEW = {.Width = static_cast<float>(SIZE), .Height = static_cast<float>(SIZE), .MaxDepth = 1.f};
    ComPtr<ID3D11Buffer> camera;
    device->CreateBuffer(&CAMERA, nullptr, camera.GetAddressOf());
    context->VSSetConstantBuffers(0, 1, camera.GetAddressOf());
    context->RSSetViewports(1, &VIEW);
    main_rows = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, -.1f, 0.f, 0.f, 1.f, 0.f};
    auto& tracing = twattila::frame_trace::internal::state.tracing;
    const auto asked_and_gone = [&](bool camera_known, bool slot_taken) {
      om::ClearMotionTargets();
      NextFrame();
      draw_rows = (camera_known ? std::optional(main_rows) : std::nullopt);
      om::internal::state.census = {};
      tracing.store(true);
      GameBinds(game);
      ListedDraw();
      if (slot_taken) context->PSSetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, camera.GetAddressOf());
      GameBinds(game);
      om::Target(context.Get(), frame_number);  // the targets are off already: not asked again
      tracing.store(false);
      return std::array{om::internal::state.census.face_rows_asked, om::internal::state.census.face_rows_gone};
    };
    Check(asked_and_gone(true, false) == std::array{1u, 0u}, "a traced frame: the normals' rows asked for once, where the targets come off, and there");
    Check(asked_and_gone(true, true) == std::array{1u, 1u}, "PLANTED another buffer at the rows' slot must be found");
    Check(asked_and_gone(false, false) == std::array{1u, 1u}, "PLANTED a frame without a known camera, its rows 0, must be found");
    draw_rows.reset();
    main_rows = {};
    om::internal::state.census = {};
  }
  {
    ComPtr<ID3D11Texture2D> smaller_color;
    D3D11_TEXTURE2D_DESC desc = COLOR;
    desc.Width = SIZE / 2;
    device->CreateTexture2D(&desc, nullptr, smaller_color.GetAddressOf());
    om::NoteSceneDepth(nullptr);
    GameBinds(game);
    ListedDraw();
    Check(Now() == game, "the display's size changed (no scene depth): nothing bound");
  }
  StopHost();
  om::NoteSceneDepth(nullptr);
  return failures;
}

// ----------------------------------------------------------------------------------------------------------------- frames

enum class Arm : uint8_t { PLAIN, MOVING, OURS, STALE };

struct DrawFacts {
  int event = 0;
  uint32_t vertex_shader = 0;
  uint32_t pixel_shader = 0;
  size_t targets = 0;
  bool listed = false;
  const om::MotionShader* row = nullptr;
};

struct Plan {
  std::string scene;                   // the scene depth's id
  std::map<int, DrawFacts> draws;      // into it, by event
  std::set<std::string> targets;       // the listed draws' and the depth
  int gbuffer_end = 0;                 // the last listed draw with three targets or more
  int listed_end = 0;
};

struct Pictures {
  std::array<std::map<std::string, uint32_t>, 3> game;  // by id: their bytes' checksums at the three points
  std::vector<uint32_t> depth;                          // 24 bits and the stencil
  std::vector<std::array<float, 2>> words;
  std::vector<std::array<float, 2>> motion;
  std::vector<uint32_t> faces;  // the triangles' normals
  std::vector<uint32_t> owners;  // the event + 1: the draw that changed the depth last; with ours the one that wrote the word last, 0 not known
  draws::Outcome outcome;
  size_t readers = 0;
  size_t swaps = 0;
  bool left_bound = false;
  double seconds = 0.0;
};

static uint32_t ShaderHash(const Frame& frame, int index) {
  static std::unordered_map<const Copy*, uint32_t> known;
  if (index < 0) return 0;
  const Copy& copy = frame.copies[static_cast<size_t>(index)];
  auto [entry, added] = known.try_emplace(&copy, 0u);
  if (added) entry->second = GameHash(copy.subresources[0].data);
  return entry->second;
}

// The first 480 bytes of the draw's vertex constants 0.
static std::vector<uint8_t> CameraConstants(const Frame& frame, const json& event) {
  for (const auto& item : event["host"]["vs"]["cb"]) {
    if (item[0].get<int>() != 0) continue;
    Subresource bytes = frame.copies[item[1].get<size_t>()].subresources[0];
    if (bytes.data.empty() && !ReadBlob(frame.folder, &bytes)) return {};
    return bytes.data.size() >= 432 ? bytes.data : std::vector<uint8_t>();
  }
  return {};
}

static void ReadDrawRows(const Frame& frame, const json& event) {
  draw_rows.reset();
  const auto bytes = CameraConstants(frame, event);
  if (bytes.empty()) return;
  draw_rows.emplace();
  std::memcpy(draw_rows->data(), &bytes[9 * 16], sizeof(Rows));
  std::memcpy(&draw_time, &bytes[26 * 16], sizeof(draw_time));
}

static Plan MakePlan(const Frame& frame) {
  Plan plan;
  std::map<std::string, size_t> depths;
  const auto depth_of = [&](const json& event) { return frame.copies[event["host"]["om"]["dsv"][0].get<size_t>()].id; };
  const auto is_draw = [](const json& event) { return event["name"] == "draw" && !event["host"]["om"]["dsv"].is_null(); };
  for (const auto& event : frame.manifest["events"]) {
    if (is_draw(event) && surface::Listed(ShaderHash(frame, event["host"]["ps"]["shader"]))) ++depths[depth_of(event)];
  }
  if (depths.empty()) return plan;
  plan.scene = std::ranges::max_element(depths, {}, [](const auto& entry) { return entry.second; })->first;
  std::map<Rows, size_t> cameras;
  for (const auto& event : frame.manifest["events"]) {
    if (!is_draw(event) || depth_of(event) != plan.scene) continue;
    const json& host = event["host"];
    DrawFacts facts = {.event = event["index"], .vertex_shader = ShaderHash(frame, host["vs"]["shader"]), .pixel_shader = ShaderHash(frame, host["ps"]["shader"]),
                       .targets = host["om"]["rtv"].size()};
    facts.listed = surface::Listed(facts.pixel_shader);
    const auto row = std::ranges::find(MOTION_ROWS, facts.vertex_shader, &om::MotionShader::hash);
    facts.row = (row != MOTION_ROWS.end() ? std::to_address(row) : nullptr);
    if (facts.listed) {
      plan.listed_end = facts.event;
      plan.gbuffer_end = (facts.targets >= 3 ? facts.event : plan.gbuffer_end);
      for (const auto& target : host["om"]["rtv"]) plan.targets.insert(frame.copies[target[1].get<size_t>()].id);
      ReadDrawRows(frame, event);
      if (draw_rows) ++cameras[*draw_rows];
    }
    plan.draws[facts.event] = facts;
  }
  plan.targets.insert(plan.scene);
  if (!cameras.empty()) main_rows = std::ranges::max_element(cameras, {}, [](const auto& entry) { return entry.second; })->first;
  return plan;
}

template <typename Texel>
static std::vector<Texel> ReadTexels(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return {};
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

static ComPtr<ID3D11Texture2D> TextureOf(ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11Texture2D> texture;
  if (view != nullptr) {
    view->GetResource(resource.GetAddressOf());
    resource.As(&texture);
  }
  return texture;
}

// Which draw changed a pixel last: its depth, or the word and the view depth beside it.
struct Owners {
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> number;
  ComPtr<ID3D11Texture2D> before;
  ComPtr<ID3D11ShaderResourceView> before_view;
  ComPtr<ID3D11ShaderResourceView> now_view;
  ComPtr<ID3D11Texture2D> owners;
  ComPtr<ID3D11UnorderedAccessView> owners_view;

  bool Make(ID3D11Texture2D* watched, DXGI_FORMAT format) {
    const auto code = Compile(R"(Texture2D<float2> before : register(t0); Texture2D<float2> now : register(t1); RWTexture2D<uint> owner : register(u0);
      cbuffer draw : register(b0) { uint number; }
      [numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) { if (any(before[id.xy] != now[id.xy])) owner[id.xy] = number; })", "cs_5_0");
    D3D11_TEXTURE2D_DESC desc = {};
    watched->GetDesc(&desc);
    constexpr D3D11_BUFFER_DESC NUMBER = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    D3D11_TEXTURE2D_DESC owner = {.Width = desc.Width, .Height = desc.Height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1},
                                  .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    const bool made = SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&NUMBER, nullptr, number.GetAddressOf())) && SUCCEEDED(device->CreateTexture2D(&desc, nullptr, before.GetAddressOf()))
                      && SUCCEEDED(device->CreateShaderResourceView(before.Get(), &view, before_view.GetAddressOf()))
                      && SUCCEEDED(device->CreateShaderResourceView(watched, &view, now_view.GetAddressOf()))
                      && SUCCEEDED(device->CreateTexture2D(&owner, nullptr, owners.GetAddressOf()))
                      && SUCCEEDED(device->CreateUnorderedAccessView(owners.Get(), nullptr, owners_view.GetAddressOf()));
    if (made) {
      constexpr std::array<UINT, 4> NONE = {};
      context->ClearUnorderedAccessViewUint(owners_view.Get(), NONE.data());
    }
    return made;
  }

  void Take(int event) const {
    context->ClearState();
    const std::array<uint32_t, 4> constants = {static_cast<uint32_t>(event) + 1};
    context->UpdateSubresource(number.Get(), 0, nullptr, constants.data(), 0, 0);
    const std::array<ID3D11ShaderResourceView*, 2> views = {before_view.Get(), now_view.Get()};
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 2, views.data());
    context->CSSetConstantBuffers(0, 1, number.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, owners_view.GetAddressOf(), nullptr);
    context->Dispatch((render_size[0] + 7) / 8, (render_size[1] + 7) / 8, 1);
    context->ClearState();
  }
};

// The camera as the add-on's places take it: rows of (ndc.xy, depth - 1, 1) to (the place from the eye, 1) / view depth.
static std::array<double, 16> InverseFromEye() {
  const auto eye = Eye(main_rows);
  const std::array<float, 3> position = {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2])};
  auto from_eye = twattila::frame_history::RowsFromEye(main_rows, position);
  for (size_t column = 0; column < 4; ++column) from_eye[8 + column] -= from_eye[12 + column];
  return twattila::frame_history::Inverse(from_eye).value();
}

// The shipped shader's places of `depth` and the draws' words; in `handed` the draws' normals as it hands them on with the places.
static std::vector<std::array<float, 4>> Places(ID3D11Texture2D* depth, ID3D11ShaderResourceView* words, ID3D11ShaderResourceView* normals, std::vector<uint32_t>* handed) {
  const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  struct {
    std::array<float, 16> inverse;
    std::array<float, 4> camera;
    std::array<uint32_t, 4> size;
  } constants = {.inverse = twattila::frame_history::Stored(InverseFromEye()), .camera = {}, .size = {render_size[0], render_size[1], 0, 0}};
  const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = sizeof(constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = &constants};
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11Texture2D> places;
  ComPtr<ID3D11Texture2D> sun;
  ComPtr<ID3D11Texture2D> faces;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 3> outputs;
  D3D11_TEXTURE2D_DESC desc = {.Width = render_size[0], .Height = render_size[1], .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                               .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  device->CreateBuffer(&buffer_desc, &initial, buffer.GetAddressOf());
  device->CreateComputeShader(__rt_positions_eye.data(), __rt_positions_eye.size(), nullptr, shader.GetAddressOf());
  device->CreateShaderResourceView(depth, &view, depth_view.GetAddressOf());
  device->CreateTexture2D(&desc, nullptr, places.GetAddressOf());
  desc.Format = DXGI_FORMAT_R32_UINT;
  device->CreateTexture2D(&desc, nullptr, faces.GetAddressOf());
  desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
  desc.Width = 8;
  desc.Height = 1;
  device->CreateTexture2D(&desc, nullptr, sun.GetAddressOf());
  device->CreateUnorderedAccessView(places.Get(), nullptr, outputs[0].GetAddressOf());
  device->CreateUnorderedAccessView(sun.Get(), nullptr, outputs[1].GetAddressOf());
  device->CreateUnorderedAccessView(faces.Get(), nullptr, outputs[2].GetAddressOf());
  context->ClearState();
  const std::array<ID3D11ShaderResourceView*, 3> inputs = {depth_view.Get(), words, normals};
  const std::array<ID3D11UnorderedAccessView*, 3> out = {outputs[0].Get(), outputs[1].Get(), outputs[2].Get()};
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
  context->CSSetShaderResources(0, 3, inputs.data());
  context->CSSetUnorderedAccessViews(0, 3, out.data(), nullptr);
  context->Dispatch((render_size[0] + 7) / 8, (render_size[1] + 7) / 8, 1);
  context->ClearState();
  *handed = ReadTexels<uint32_t>(faces.Get());
  return ReadTexels<std::array<float, 4>>(places.Get());
}

static std::vector<std::array<float, 4>> places_drawn;   // with the draws' own view depth
static std::vector<std::array<float, 4>> places_stored;  // from the depth alone
static std::vector<uint32_t> faces_drawn;                // the normals handed on with the first
static std::vector<uint32_t> faces_stored;               // and with the second: no place is a draw's own there

static Pictures Run(Frame* frame, const Plan& plan, Arm arm, int rounds, bool want_places) {
  const auto started = std::chrono::steady_clock::now();
  Pictures pictures;
  frame->host_objects.clear();
  const bool patched = arm == Arm::OURS || arm == Arm::STALE;
  std::set<ID3D11PixelShader*> told;
  made_objects = {};
  if (patched) {
    made_objects.pixel_code = [](std::span<const uint8_t> code) {
      twattila::view_share::Repatched(nullptr, code.data(), GameHash(code));
      reshade::api::shader_desc desc = {};
      desc.code = code.data();
      desc.code_size = code.size();
      const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::pixel_shader, 1, &desc};
      surface::internal::OnCreatePipeline(&mock_device, {}, 1, &subobject);
      return std::span(static_cast<const uint8_t*>(desc.code), desc.code_size);
    };
    // As ReShade hands a D3D11 blend state over: all eight entries, and back with IndependentBlendEnable where they differ.
    made_objects.blend_state = [](D3D11_BLEND_DESC* desc) {
      reshade::api::blend_desc blend = {};
      for (size_t target = 0; target < 8; ++target) {
        const auto& entry = desc->RenderTarget[desc->IndependentBlendEnable ? target : 0];
        blend.blend_enable[target] = entry.BlendEnable != FALSE;
        blend.render_target_write_mask[target] = entry.RenderTargetWriteMask;
      }
      const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::blend_state, 1, &blend};
      if (!surface::internal::OnCreatePipeline(&mock_device, {}, 1, &subobject)) return;
      for (size_t target = 1; target < 8 && !desc->IndependentBlendEnable; ++target) desc->RenderTarget[target] = desc->RenderTarget[0];
      desc->IndependentBlendEnable = TRUE;
      for (size_t target = 0; target < 8; ++target) {
        desc->RenderTarget[target].BlendEnable = blend.blend_enable[target] ? TRUE : FALSE;
        desc->RenderTarget[target].RenderTargetWriteMask = blend.render_target_write_mask[target];
      }
    };
  }
  if (arm != Arm::PLAIN) {
    StartHost();
    made_objects.pixel_shader = [](ID3D11PixelShader* shader, std::span<const uint8_t> code, std::span<const uint8_t> made_from) {
      reshade::api::shader_desc desc = {};
      desc.code = made_from.data();
      desc.code_size = made_from.size();
      const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::pixel_shader, 1, &desc};
      renodx::utils::pipeline::PipelineInfo info;
      info.pipeline = {reinterpret_cast<uint64_t>(shader)};
      info.shader_details.push_back({.subobject_index = 0, .shader_hash = GameHash(code), .stage = reshade::api::pipeline_stage::pixel_shader});
      om::internal::OnInitPipeline(&info, 1, &subobject);
    };
  }
  Owners owners;
  Owners writers;  // of the words
  ID3D11Texture2D* words_of = nullptr;
  const auto pass_of = [] { return std::pair{om::internal::state.objects.drawn_depth.Get(), om::internal::state.objects.drawn_motion.Get()}; };
  for (int round = 1; round <= rounds; ++round) {
    ComPtr<ID3D11Texture2D> scene;
    std::optional<Bound> game_bound;  // the game's last bind
    Bound left;                       // and all that stood there after the draw
    ComPtr<ID3D11Buffer> left_rows;   // the normals' rows too
    size_t scene_draws = 0;
    const auto take = [&](size_t point, draws::Outcome* outcome) {
      std::set<std::string> done;
      for (const auto& copy : frame->copies) {
        if (copy.kind != "texture2d" || !plan.targets.contains(copy.id) || !done.insert(copy.id).second) continue;
        if (const auto live = outcome->live.find(copy.id); live != outcome->live.end() && live->second.resource) {
          uint32_t sum = 0;
          for (const auto& bytes : Read(live->second.resource.Get(), copy)) sum = (sum * 31) + Crc(bytes);
          pictures.game[point][copy.id] = sum;
        }
      }
    };
    const draws::Around around = {
        .before = [&](const json& event, draws::Outcome*) {
          const auto facts = plan.draws.find(event["index"].get<int>());
          const bool of_scene = facts != plan.draws.end();
          if (of_scene && !scene) {
            ComPtr<ID3D11DepthStencilView> view;
            context->OMGetRenderTargets(0, nullptr, view.GetAddressOf());
            scene = TextureOf(view.Get());
            const Bound bound = Now();
            if (arm == Arm::PLAIN) owners.Make(scene.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
            // Every round's resources are new ones: the host knows the scene's depth from its last frame.
            if (arm != Arm::PLAIN && round == 1) MakeTargets(scene.Get());
            if (patched) om::NoteSceneDepth(scene.Get());
            Bind(bound);
          }
          if (arm == Arm::PLAIN) {
            if (of_scene) context->CopyResource(owners.before.Get(), scene.Get());
            return;
          }
          if (event["name"] != "draw") return;
          // The replay sets each draw's state from nothing (BindHost); in the game the rows stay where the add-on left them: its own calls never
          // set this slot while it draws the scene.
          ComPtr<ID3D11Buffer> game_rows;
          context->PSGetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, game_rows.GetAddressOf());
          if (!game_rows) context->PSSetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, left_rows.GetAddressOf());
          const Bound bound = Now();
          if (game_bound && *game_bound == bound) {
            Bind(left);  // no bind of the game's between the two
          } else {
            game_bound = bound;
            GameBinds(bound);
          }
          if (arm == Arm::OURS && round == rounds && of_scene && pass_of().first != nullptr) {
            // Another texture after a pass that swapped the pair: who wrote before it is not known there.
            if (words_of != pass_of().first) {
              writers = {};
              words_of = (writers.Make(pass_of().first, DXGI_FORMAT_R32G32_FLOAT) ? pass_of().first : nullptr);
            }
            if (words_of != nullptr) context->CopyResource(writers.before.Get(), words_of);
          }
          const auto* row = (of_scene ? facts->second.row : nullptr);
          const bool due = om::internal::standing_due.load() && surface::Listed(ShaderHash(*frame, event["host"]["ps"]["shader"]));
          if (due || row != nullptr) ReadDrawRows(*frame, event);  // this draw's camera, what stands too
          if (due) om::internal::BindStandingTargets(context.Get());
          if (row == nullptr) return;
          const json& draw = event["host"]["draw"];
          if (draw["kind"] == "draw") {
            action::CommandContext<action::DrawArguments> command = {
                .cmd_list = &commands,
                .arguments = {.vertex_count = draw["vertex_count"], .instance_count = draw["instance_count"], .first_vertex = draw["first_vertex"], .first_instance = draw["first_instance"]},
                .callback_data = row};
            om::internal::OnMovingDraw.operator()<void>(command);
          } else if (draw["kind"] == "indexed") {
            action::CommandContext<action::DrawIndexedArguments> command = {
                .cmd_list = &commands,
                .arguments = {.index_count = draw["index_count"], .instance_count = draw["instance_count"], .first_index = draw["first_index"],
                              .vertex_offset = draw["vertex_offset"], .first_instance = draw["first_instance"]},
                .callback_data = row};
            om::internal::OnMovingDraw.operator()<void>(command);
          }
        },
        .after = [&](const json& event, draws::Outcome* outcome) {
          const int index = event["index"];
          const auto facts = plan.draws.find(index);
          const bool of_scene = facts != plan.draws.end();
          if (arm == Arm::PLAIN) {
            if (of_scene) owners.Take(index);
          } else if (event["name"] == "draw") {
            // The next draw's state is set from nothing: the game's bindings back at once.
            if (om::internal::targets_kept.load() || om::internal::bindings_kept.load()) om::internal::RestoreBindings(context.Get());
            left = Now();
            context->PSGetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, left_rows.ReleaseAndGetAddressOf());
            if (of_scene && ++scene_draws % 300 == 0) {
              const auto pair = pass_of();
              om::Target(context.Get(), frame_number);
              ++pictures.readers;
              pictures.swaps += (pair != pass_of() ? 1u : 0u);
              if (arm == Arm::STALE) {
                om::internal::standing_bound.store(left.Ours());
                om::internal::standing_due.store(false);
              } else {
                left = Now();
              }
            }
            if (arm == Arm::OURS && round == rounds && of_scene && words_of != nullptr && words_of == pass_of().first) {
              writers.Take(index);
              Bind(left);
            }
          }
          if (round != rounds) return;
          if (index == plan.gbuffer_end) {
            take(0, outcome);
            pictures.depth = ReadTexels<uint32_t>(scene.Get());
            if (arm == Arm::PLAIN) {
              pictures.owners = ReadTexels<uint32_t>(owners.owners.Get());
            } else {
              const auto pair = pass_of();
              const auto targets = om::Target(context.Get(), frame_number);
              pictures.swaps += (pair != pass_of() ? 1u : 0u);
              left = Now();
              if (targets.drawn_depth) {
                pictures.words = ReadTexels<std::array<float, 2>>(TextureOf(targets.drawn_depth.Get()).Get());
                pictures.motion = ReadTexels<std::array<float, 2>>(TextureOf(targets.drawn_motion.Get()).Get());
                if (targets.drawn_face) pictures.faces = ReadTexels<uint32_t>(TextureOf(targets.drawn_face.Get()).Get());
                if (arm == Arm::OURS && words_of != nullptr) pictures.owners = ReadTexels<uint32_t>(writers.owners.Get());
              }
              if (arm == Arm::OURS && want_places) {
                places_drawn = Places(scene.Get(), targets.drawn_depth.Get(), targets.drawn_face.Get(), &faces_drawn);
                places_stored = Places(scene.Get(), nullptr, targets.drawn_face.Get(), &faces_stored);
              }
            }
          }
          if (index == plan.listed_end) take(1, outcome);
        }};
    pictures.outcome = draws::Replay(frame, around);
    // The frame's end: its targets, then the present.
    for (const auto& copy : frame->copies) {
      if (copy.kind != "texture2d" || (copy.desc["BindFlags"].get<UINT>() & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_DEPTH_STENCIL)) == 0 || pictures.game[2].contains(copy.id)) continue;
      if (const auto live = pictures.outcome.live.find(copy.id); round == rounds && live != pictures.outcome.live.end() && live->second.resource) {
        uint32_t sum = 0;
        for (const auto& bytes : Read(live->second.resource.Get(), copy)) sum = (sum * 31) + Crc(bytes);
        pictures.game[2][copy.id] = sum;
      }
    }
    if (arm != Arm::PLAIN) {
      Bind(left);
      om::Resolve(context.Get(), frame_number);
      om::ClearMotionTargets();
      pictures.left_bound = pictures.left_bound || Now().Ours();
      NextFrame();
    }
    pictures.outcome.live.clear();
  }
  if (arm != Arm::PLAIN) {
    StopHost();
    om::NoteSceneDepth(nullptr);
  }
  made_objects = {};
  frame->host_objects.clear();
  pictures.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  return pictures;
}

struct Judged {
  size_t pixels = 0;
  size_t own = 0;
  size_t standing = 0;      // pixels of listed draws that cannot move
  size_t standing_own = 0;  // with their own
  size_t off = 0;
  size_t wrong_sign = 0;
  size_t older = 0;  // the word is of a draw before the one that changed the depth last
  std::map<std::array<uint32_t, 3>, size_t> later;  // a plant's word on another surface or the other way round: the depth's shader, the word's, how often
  size_t lost = 0;     // a moving draw's word or motion gone
  size_t covered = 0;  // what stands was drawn over it at the same depth: its surface is the one the picture shows
  size_t moving = 0;
  double worst_off = 0.0;  // of what S3 allows
  std::map<std::pair<uint32_t, uint32_t>, std::array<size_t, 2>> shaders;  // pixels, without their own
};

// The view depth of the pixel's own draw as rt_positions_eye takes it: 0 none.
static float OwnViewDepth(const std::array<float, 2>& own, double z) {
  const bool stands = own[0] <= -2.f;
  const double own_z = stands ? std::bit_cast<float>(std::bit_cast<uint32_t>(own[0]) & 0x3FFFFFFFu) : std::abs(own[0]);
  return std::abs(own_z - z) <= (stands ? 1.5 : 6.0) / 16777216.0 ? own[1] : 0.f;
}

static Judged JudgeArm(const Plan& plan, const Pictures& plain, const Pictures& moving, const Pictures& arm) {
  Judged judged;
  if (arm.words.empty() || arm.words.size() != plain.owners.size() || moving.words.size() != arm.words.size()) return judged;
  const auto inverse = InverseFromEye();
  const auto eye = Eye(main_rows);
  const double far_out = std::max({std::abs(eye[0]), std::abs(eye[1]), std::abs(eye[2])});
  for (size_t at = 0; at < plain.owners.size(); ++at) {
    const uint32_t stored = arm.depth[at] & 0xFFFFFFu;
    if (stored == 0xFFFFFFu) continue;
    ++judged.pixels;
    const double z = stored / 16777215.0;
    const auto owner = plan.draws.find(static_cast<int>(plain.owners[at]) - 1);
    const DrawFacts facts = (owner != plan.draws.end() ? owner->second : DrawFacts{});
    auto& shader = judged.shaders[{facts.vertex_shader, facts.pixel_shader}];
    ++shader[0];
    const float own = OwnViewDepth(arm.words[at], z);
    if (surface::Listed(facts.pixel_shader) && facts.row == nullptr) {
      ++judged.standing;
      judged.standing_own += (own != 0.f ? 1u : 0u);
    }
    if (own == 0.f) {
      ++shader[1];
    } else {
      ++judged.own;
      const double ndc_x = (((static_cast<double>(at % render_size[0]) + 0.5) / render_size[0]) * 2.0) - 1.0;
      const double ndc_y = 1.0 - (((static_cast<double>(at / render_size[0]) + 0.5) / render_size[1]) * 2.0);
      const auto view = [&](double depth) { return 1.0 / ((inverse[12] * ndc_x) + (inverse[13] * ndc_y) + (inverse[14] * (depth - 1.0)) + inverse[15]); };
      const double truth = view(z);
      // A step of the depth, and what the game's vertex shader rounds in float32 on its way to clip z and w: of w as it is, of z divided by
      // w, which the depth's curve makes larger by distance / near plane (its own error, and the larger one from about 10 m on).
      const double step = std::abs(view(z + (1.0 / 16777215.0)) - truth);
      const double rounded = 8.0 / 16777216.0 * (far_out + truth);
      const double allowed = step + rounded + (step * 16777215.0 * rounded / truth);
      const double off = std::abs(std::abs(own) - truth) / allowed;
      judged.off += (off > 1.0 ? 1u : 0u);
      judged.worst_off = std::max(judged.worst_off, off);
      // Two surfaces at the same depth: the later draw passes the game's test (LESS_EQUAL, the grass's colour EQUAL), changes no depth and is drawn over the first.
      const uint32_t writer = (arm.owners.empty() || arm.owners[at] == 0 ? plain.owners[at] : arm.owners[at]);
      const auto wrote = plan.draws.find(static_cast<int>(writer) - 1);
      const uint32_t pixel_shader = (wrote != plan.draws.end() ? wrote->second.pixel_shader : 0);
      judged.wrong_sign += ((own < 0.f) != surface::Plant(pixel_shader) ? 1u : 0u);
      judged.older += (writer < plain.owners[at] ? 1u : 0u);
      if ((own < 0.f) != surface::Plant(facts.pixel_shader)) ++judged.later[{facts.pixel_shader, pixel_shader, writer > plain.owners[at] ? 1u : 0u}];
    }
    if (facts.row != nullptr && moving.words[at][0] > -2.f && OwnViewDepth(moving.words[at], z) != 0.f) {
      ++judged.moving;
      const bool covered = arm.words[at][0] <= -2.f && own != 0.f;
      const bool same = std::memcmp(&moving.words[at], &arm.words[at], 8) == 0 && std::memcmp(&moving.motion[at], &arm.motion[at], 8) == 0;
      judged.covered += (covered ? 1u : 0u);
      judged.lost += (!covered && !same ? 1u : 0u);
    }
  }
  return judged;
}

// The draws' normals (S6), by the places of their own view depths.
struct Faces {
  size_t own = 0;         // pixels with a view depth of their own
  size_t missing = 0;     // of them without a normal
  size_t wrong_mark = 0;  // a card's mark on another shader's pixel, or missing on a card's
  size_t away = 0;        // looks away from the camera
  size_t flat = 0;        // the neighbours to the left, right, above and below lie on one plane with it
  size_t off = 0;         // of them: more than half a degree from that plane's normal
  double sum = 0.0;       // the flat ones' angles, radians
  struct Shader {
    size_t pixels = 0;  // with a normal
    size_t flat = 0;
    size_t off = 0;     // of the flat ones
    size_t facets = 0;  // the flat ones whose four neighbours have the pixel's own normal within a quarter of a degree
    size_t facets_off = 0;
    size_t nine = 0;    // the flat ones whose four diagonal neighbours lie on the plane too
    size_t nine_off = 0;

    // Fewer are not judged.
    [[nodiscard]] bool FacetsAsked() const { return facets >= 1000; }
    [[nodiscard]] bool NineAsked() const { return nine >= 300; }
    [[nodiscard]] bool Wrong() const { return (FacetsAsked() && facets_off * 20 > facets) || (NineAsked() && nine_off * 4 > nine); }
  };
  std::map<std::string, std::map<uint32_t, Shader>> kinds;  // by the kind of draw and its pixel shader

  // The shaders of `kind` with wrong normals.
  [[nodiscard]] std::string Wrong(const std::string& kind) const {
    std::string wrong;
    for (const auto& [hash, shader] : kinds.at(kind)) {
      if (shader.Wrong()) wrong += std::format(" {:08X}", hash);
    }
    return wrong;
  }
};

enum class Mirrored : uint8_t { NONE, ALL, EVERY_SECOND };

// `mirrored`: which normals of the draws of `mirrored_kind` are read with x and y changed (the planted faults).
static Faces JudgeFaces(const Plan& plan, const Pictures& plain, const Pictures& arm, Mirrored mirrored = Mirrored::NONE, const std::string& mirrored_kind = {}) {
  // object_motion.hpp MotionKind's order.
  constexpr std::array<const char*, 9> KINDS = {"wind", "soldiers", "rigid", "deformed", "history", "sprites", "strips", "particles", "sea"};
  constexpr double HALF_A_DEGREE = 0.5 / 57.29577951;
  using Place = std::array<double, 3>;
  Faces faces;
  if (arm.faces.size() != plain.owners.size() || arm.words.size() != plain.owners.size()) return faces;
  const auto inverse = InverseFromEye();
  const auto dot = [](const Place& a, const Place& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
  const auto minus = [](const Place& a, const Place& b) { return Place{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
  const auto place_of = [&](size_t at) -> std::optional<Place> {
    const double z = (arm.depth[at] & 0xFFFFFFu) / 16777215.0;
    const double own = (z < 1.0 ? std::abs(OwnViewDepth(arm.words[at], z)) : 0.0);
    if (own == 0.0) return std::nullopt;
    const double x = (((static_cast<double>(at % render_size[0]) + 0.5) / render_size[0]) * 2.0) - 1.0;
    const double y = 1.0 - (((static_cast<double>(at / render_size[0]) + 0.5) / render_size[1]) * 2.0);
    // The pixel's way: the same for every depth but for what the rows are rounded by.
    Place place = {};
    for (size_t axis = 0; axis < 3; ++axis) place[axis] = own * ((inverse[4 * axis] * x) + (inverse[(4 * axis) + 1] * y) + (inverse[(4 * axis) + 2] * (z - 1.0)) + inverse[(4 * axis) + 3]);
    return place;
  };
  // Donut utils.hlsli octToNdirUnorm32, of length 1.
  const auto normal_of = [&](uint32_t packed) {
    const double u = ((packed & 0xFFFFu) / 65534.0 * 2.0) - 1.0;
    const double v = ((packed >> 16) / 65534.0 * 2.0) - 1.0;
    Place normal = {u, v, 1.0 - std::abs(u) - std::abs(v)};
    if (normal[2] < 0.0) {
      normal[0] = (1.0 - std::abs(v)) * (u >= 0.0 ? 1.0 : -1.0);
      normal[1] = (1.0 - std::abs(u)) * (v >= 0.0 ? 1.0 : -1.0);
    }
    const double length = std::sqrt(dot(normal, normal));
    return Place{normal[0] / length, normal[1] / length, normal[2] / length};
  };
  const size_t width = render_size[0];
  for (size_t at = width; at + width < arm.faces.size(); ++at) {
    const auto place = place_of(at);
    if (!place) continue;
    ++faces.own;
    const auto writer = (arm.owners.empty() || arm.owners[at] == 0 ? plain.owners[at] : arm.owners[at]);
    const auto wrote = plan.draws.find(static_cast<int>(writer) - 1);
    const uint32_t pixel_shader = (wrote != plan.draws.end() ? wrote->second.pixel_shader : 0);
    const uint32_t mark = surface::FaceMark(pixel_shader);
    const uint32_t packed = arm.faces[at];
    if (mark != 0 || packed >= dxbc::FACE_MARKS) {
      faces.wrong_mark += (packed != mark ? 1u : 0u);
      continue;
    }
    if (packed == 0) {
      ++faces.missing;
      continue;
    }
    const std::string kind = (wrote != plan.draws.end() && wrote->second.row != nullptr ? KINDS.at(static_cast<size_t>(wrote->second.row->kind)) : "standing");
    auto& shader = faces.kinds[kind][pixel_shader];
    ++shader.pixels;
    // A neighbour is read as if it were of this kind too.
    const bool planted = mirrored != Mirrored::NONE && kind == mirrored_kind;
    const auto read = [&](size_t pixel) {
      const bool here = planted && (mirrored == Mirrored::ALL || ((pixel % width) + (pixel / width)) % 2 == 0);
      return normal_of(here ? std::rotl(arm.faces[pixel], 16) : arm.faces[pixel]);
    };
    const Place normal = read(at);
    faces.away += (dot(normal, *place) > 1e-3 * std::sqrt(dot(*place, *place)) ? 1u : 0u);
    std::array<std::optional<Place>, 4> beside = {place_of(at - 1), place_of(at + 1), place_of(at - width), place_of(at + width)};
    if (std::ranges::any_of(beside, [](const auto& one) { return !one.has_value(); })) continue;
    std::array<Place, 2> along = {};
    bool flat = true;
    for (size_t axis = 0; axis < 2; ++axis) {
      along[axis] = minus(*beside[(2 * axis) + 1], *beside[2 * axis]);
      const Place bend = minus(minus(*beside[(2 * axis) + 1], *place), minus(*place, *beside[2 * axis]));
      flat = flat && std::sqrt(dot(bend, bend)) < 2e-3 * std::sqrt(dot(along[axis], along[axis]));
    }
    if (!flat) continue;
    const Place plane = {(along[1][1] * along[0][2]) - (along[1][2] * along[0][1]), (along[1][2] * along[0][0]) - (along[1][0] * along[0][2]),
                         (along[1][0] * along[0][1]) - (along[1][1] * along[0][0])};
    const double angle = std::acos(std::min(1.0, std::abs(dot(plane, normal)) / std::sqrt(dot(plane, plane))));
    ++faces.flat;
    faces.sum += angle;
    const bool off = angle > HALF_A_DEGREE;
    faces.off += (off ? 1u : 0u);
    ++shader.flat;
    shader.off += (off ? 1u : 0u);
    const std::array<size_t, 4> around = {at - 1, at + 1, at - width, at + width};
    if (std::ranges::all_of(around, [&](size_t one) {
          return arm.faces[one] != 0 && arm.faces[one] < dxbc::FACE_MARKS && dot(read(one), normal) > std::cos(HALF_A_DEGREE / 2.0);
        })) {
      ++shader.facets;
      shader.facets_off += (off ? 1u : 0u);
    }
    const size_t column = at % width;
    if (column == 0 || column + 1 == width) continue;
    const std::array<size_t, 4> corners = {at - width - 1, at - width + 1, at + width - 1, at + width + 1};
    if (std::ranges::all_of(corners, [&](size_t one) {
          const auto corner = place_of(one);
          if (!corner) return false;
          const Place away = minus(*corner, *place);
          return std::abs(dot(plane, away)) < 2e-3 * std::sqrt(dot(plane, plane) * dot(away, away));
        })) {
      ++shader.nine;
      shader.nine_off += (off ? 1u : 0u);
    }
  }
  return faces;
}

static double Percent(size_t part, size_t whole) { return whole == 0 ? 0.0 : 100.0 * static_cast<double>(part) / static_cast<double>(whole); }

// Where two arms' depth and stencil are not the same, by the shaders of the pixel's draw.
static size_t DepthApart(const Plan& plan, const Pictures& plain, const Pictures& one, const Pictures& other, const char* what) {
  size_t apart = 0;
  size_t stencil = 0;
  std::array<size_t, 3> steps = {};  // of the 24-bit depth: 1, 2 to 4, more
  std::map<std::pair<uint32_t, uint32_t>, size_t> shaders;
  for (size_t at = 0; at < std::min(one.depth.size(), other.depth.size()); ++at) {
    if (one.depth[at] == other.depth[at]) continue;
    ++apart;
    stencil += ((one.depth[at] ^ other.depth[at]) >> 24 != 0 ? 1u : 0u);
    const int step = std::abs(static_cast<int>(one.depth[at] & 0xFFFFFFu) - static_cast<int>(other.depth[at] & 0xFFFFFFu));
    if (step != 0) ++steps[step == 1 ? 0 : (step <= 4 ? 1 : 2)];
    const auto owner = plan.draws.find(static_cast<int>(plain.owners[at]) - 1);
    if (owner != plan.draws.end()) ++shaders[{owner->second.vertex_shader, owner->second.pixel_shader}];
  }
  size_t pictures = 0;
  for (const auto& [id, sum] : one.game[0]) pictures += (other.game[0].contains(id) && other.game[0].at(id) == sum ? 0u : 1u);
  std::printf("  %s: %zu pixels' depth and stencil apart (%zu stencil; the depth by one step %zu, by two to four %zu, by more %zu), %zu pictures after the G-buffer\n", what, apart, stencil, steps[0],
              steps[1], steps[2], pictures);
  std::vector<std::pair<size_t, std::pair<uint32_t, uint32_t>>> most;
  for (const auto& [hashes, pixels] : shaders) most.emplace_back(pixels, hashes);
  std::ranges::sort(most, std::greater());
  for (size_t index = 0; index < std::min<size_t>(most.size(), 6); ++index) std::printf("    %08X / %08X: %zu\n", most[index].second.first, most[index].second.second, most[index].first);
  return apart;
}

// The draws whose counts are not the same in two arms: vertices in, primitives in, vertex, pixel and compute shader runs.
static std::array<size_t, 5> CountsApart(const Pictures& one, const Pictures& other, const char* what) {
  constexpr std::array<size_t, 5> COUNTS = {0, 1, 2, 7, 10};  // of D3D11_QUERY_DATA_PIPELINE_STATISTICS
  std::array<size_t, 5> apart = {};
  std::array<std::array<uint64_t, 5>, 2> sums = {};
  for (const auto& [index, counts] : one.outcome.counts) {
    const auto found = other.outcome.counts.find(index);
    if (found == other.outcome.counts.end()) continue;
    for (size_t count = 0; count < COUNTS.size(); ++count) {
      sums[0][count] += counts[COUNTS[count]];
      sums[1][count] += found->second[COUNTS[count]];
      apart[count] += (counts[COUNTS[count]] != found->second[COUNTS[count]] ? 1u : 0u);
    }
  }
  std::printf("  %s: draws with other counts: %zu vertices, %zu primitives, %zu vertex runs (%llu | %llu), %zu pixel runs (%llu | %llu), %zu compute runs\n", what, apart[0], apart[1], apart[2],
              sums[0][2], sums[1][2], apart[3], sums[0][3], sums[1][3], apart[4]);
  return apart;
}

static int JudgeFrame(const std::string& folder, int rounds, const std::string& places, double least, bool again) {
  Frame frame;
  if (!LoadFrame(folder, &frame, true)) return 2;
  const Plan plan = MakePlan(frame);
  if (plan.gbuffer_end == 0) {
    std::printf("no listed draw in %s\n", folder.c_str());
    return 2;
  }
  for (const auto& copy : frame.copies) {
    if (copy.id != plan.scene) continue;
    render_size = {copy.desc["Width"].get<UINT>(), copy.desc["Height"].get<UINT>()};
    break;
  }
  const auto count = [&](const auto& what) { return std::ranges::count_if(plan.draws, [&](const auto& entry) { return what(entry.second); }); };
  std::printf("%s: %u x %u, %zu draws into the scene's depth, %lld of listed shaders, %lld that can move; the G-buffer ends with event %d, the listed ones with %d\n", folder.c_str(),
              render_size[0], render_size[1], plan.draws.size(), static_cast<long long>(count([](const DrawFacts& draw) { return draw.listed; })),
              static_cast<long long>(count([](const DrawFacts& draw) { return draw.row != nullptr; })), plan.gbuffer_end, plan.listed_end);
  const Pictures plain = Run(&frame, plan, Arm::PLAIN, 1, false);
  const Pictures moving = Run(&frame, plan, Arm::MOVING, rounds, false);
  const Pictures ours = Run(&frame, plan, Arm::OURS, rounds, true);
  for (const auto& note : ours.outcome.notes) {
    if (std::ranges::find(plain.outcome.notes, note) == plain.outcome.notes.end()) std::printf("  only with ours: %s\n", note.c_str());
  }
  std::printf("  %.0f, %.0f and %.0f s; %zu draws, %zu not bound; %zu readers in the middle, %zu of them changed the pair\n", plain.seconds, moving.seconds, ours.seconds,
              ours.outcome.drawn, ours.outcome.refused, ours.readers, ours.swaps);
  DepthApart(plan, plain, plain, moving, "without ours against what moves alone");
  DepthApart(plan, plain, moving, ours, "what moves alone against ours");
  if (again) {
    const Pictures second = Run(&frame, plan, Arm::MOVING, rounds, false);
    DepthApart(plan, plain, moving, second, "what moves alone, twice");
    CountsApart(moving, second, "what moves alone, twice");
  }
  // `moving` is the frame as the add-on without this step shows it: its vertex shaders for what moves on its own are recompiled ones, and the driver
  // rounds a few of their pixels' depths differently from the game's (above). This step has to leave that frame alone, bit for bit.
  constexpr std::array<const char*, 3> POINTS = {"after the G-buffer", "after the last listed draw", "at the frame's end"};
  for (size_t point = 0; point < POINTS.size(); ++point) {
    size_t apart = 0;
    for (const auto& [id, sum] : moving.game[point]) {
      const auto found = ours.game[point].find(id);
      const bool same = found != ours.game[point].end() && found->second == sum;
      if (!same) std::printf("  %s is another picture %s\n", id.c_str(), POINTS[point]);
      apart += (same ? 0u : 1u);
    }
    Check(apart == 0 && !moving.game[point].empty(), std::format("S1 the game's pictures {}", POINTS[point]), std::format("{} of {} differ", apart, moving.game[point].size()));
  }
  Check(moving.depth == ours.depth && !ours.depth.empty(), "S1 depth and stencil, every pixel");
  // How often a vertex or pixel shader runs is no picture (the card shares vertices and shades tiles as it comes to them): said, not judged.
  // The vertices and primitives that go in and the compute runs are.
  const auto runs_apart = CountsApart(moving, ours, "what moves alone against ours");
  Check(ours.outcome.different == moving.outcome.different && ours.outcome.compared == moving.outcome.compared && ours.outcome.refused == moving.outcome.refused && runs_apart[0] == 0 && runs_apart[1] == 0 && runs_apart[4] == 0,
        "S1 the recording's own pictures", std::format("{} of {} differ with ours, {} without this step, {} with the game's draws alone", ours.outcome.different, ours.outcome.compared,
                                                       moving.outcome.different, plain.outcome.different));
  const Judged judged = JudgeArm(plan, plain, moving, ours);
  std::vector<std::pair<size_t, std::string>> without;
  for (const auto& [shaders, pixels] : judged.shaders) {
    if (pixels[1] != 0) {
      without.emplace_back(pixels[1], std::format("  without its own: {:08X} / {:08X}{} {} of its {} pixels ({:.3f} % of all)", shaders.first, shaders.second,
                                                  (surface::Listed(shaders.second) ? " (listed)" : ""), pixels[1], pixels[0], Percent(pixels[1], judged.pixels)));
    }
  }
  std::ranges::sort(without, std::greater());
  for (size_t index = 0; index < without.size() && index < 24; ++index) std::printf("%s\n", without[index].second.c_str());
  Check(Percent(judged.own, judged.pixels) >= least, "S2 the draw's own view depth is there", std::format("{:.3f} % of {} pixels", Percent(judged.own, judged.pixels), judged.pixels));
  // Where nearly all of the picture moves, what stands is a small part of it: asked alone.
  Check(judged.standing != 0 && Percent(judged.standing_own, judged.standing) >= least, "S2 what stands has it",
        std::format("{:.3f} % of {} pixels", Percent(judged.standing_own, judged.standing), judged.standing));
  // A shader that never writes it is a small part of the picture: asked of each alone.
  std::string silent;
  for (const auto& [shaders, pixels] : judged.shaders) {
    if (surface::Listed(shaders.second) && pixels[0] >= 1000 && pixels[1] * 10 > pixels[0]) silent += std::format(" {:08X} / {:08X}", shaders.first, shaders.second);
  }
  Check(silent.empty(), "S2 no listed shader is without it on more than a tenth of its pixels", "without:" + silent);
  Check(judged.own != 0 && Percent(judged.off, judged.own) <= 0.1, "S3 it is the pixel's view depth",
        std::format("{:.4f} % further off than allowed, the worst {:.2f} times that", Percent(judged.off, judged.own), judged.worst_off));
  Check(judged.own != 0 && Percent(judged.wrong_sign, judged.own) <= 0.01, "S3 below 0 on plants alone", std::format("{} pixels wrong", judged.wrong_sign));
  for (const auto& [shaders, pixels] : judged.later) {
    std::printf("    the depth is %08X's, the word %08X's (%s): %zu\n", shaders[0], shaders[1], (shaders[2] != 0 ? "drawn later" : "not later"), pixels);
  }
  Check(judged.own != 0 && Percent(judged.older, judged.own) <= 0.01, "S3 no word of a surface that is covered", std::format("{} pixels", judged.older));
  const Faces faces = JudgeFaces(plan, plain, ours);
  Check(faces.own != 0 && Percent(faces.missing, faces.own) <= 0.01, "S6 the drawn triangle's normal is there", std::format("{} of {} pixels without", faces.missing, faces.own));
  Check(faces.own != 0 && faces.wrong_mark == 0, "S6 the cards' marks on the cards alone", std::format("{} pixels wrong", faces.wrong_mark));
  Check(faces.own != 0 && Percent(faces.away, faces.own) <= 0.01, "S6 it looks to the camera", std::format("{} pixels away", faces.away));
  Check(faces.flat != 0 && Percent(faces.off, faces.flat) <= 5.0, "S6 where five pixels lie on one plane it is that plane's",
        std::format("{:.3f} % of {} more than half a degree off, {:.5f} rad in the mean", Percent(faces.off, faces.flat), faces.flat, faces.sum / std::max<size_t>(faces.flat, 1)));
  for (const auto& [kind, shaders] : faces.kinds) {
    bool facets_asked = false;
    bool nine_asked = false;
    for (const auto& [hash, shader] : shaders) {
      facets_asked = facets_asked || shader.FacetsAsked();
      nine_asked = nine_asked || shader.NineAsked();
      if (shader.flat == 0) continue;
      std::printf("    %s, %08X: %zu pixels, %zu flat (%.1f %%), %zu of them off (%.1f %%); %zu as a facet, %zu of them off%s; %zu of nine on the plane, %zu of them off%s\n", kind.c_str(), hash,
                  shader.pixels, shader.flat, Percent(shader.flat, shader.pixels), shader.off, Percent(shader.off, shader.flat), shader.facets, shader.facets_off,
                  (shader.FacetsAsked() ? "" : " NOT ASKED"), shader.nine, shader.nine_off, (shader.NineAsked() ? "" : " NOT ASKED"));
    }
    if (!facets_asked && !nine_asked) {
      std::printf("  NOT JUDGED: S6 the normals of %s (no shader with 1000 pixels of whole facets or 300 of nine on a plane)\n", kind.c_str());
      continue;
    }
    const std::string wrong = faces.Wrong(kind);
    Check(wrong.empty(), std::format("S6 no shader of {} has the wrong normals", kind), "wrong:" + wrong);
    if (facets_asked) {
      Check(!JudgeFaces(plan, plain, ours, Mirrored::ALL, kind).Wrong(kind).empty(), std::format("PLANTED mirrored normals of {} must be found", kind));
    }
    if (nine_asked) {
      Check(!JudgeFaces(plan, plain, ours, Mirrored::EVERY_SECOND, kind).Wrong(kind).empty(), std::format("PLANTED every second normal of {} mirrored must be found", kind));
    }
  }
  // What the rays get: the pass that makes their places hands each normal on where the place is of the draw's own view depth, else 0
  // (rt_positions.cs_5_0.hlsl `faces`). Not asked bit for bit: the shader compares the word in float32, OwnViewDepth in double, and the
  // two part only where a word lies right at the limit.
  const auto handed_wrong = [&](const std::vector<uint32_t>& handed) {
    size_t wrong = 0;
    for (size_t at = 0; at < ours.faces.size(); ++at) {
      const uint32_t stored = ours.depth[at] & 0xFFFFFFu;
      const bool own = stored != 0 && stored != 0xFFFFFFu && OwnViewDepth(ours.words[at], stored / 16777215.0) != 0.f;
      uint32_t face = own ? ours.faces[at] : 0u;
      // Whether it is a plant's (a word below 0), in the lowest bit of the upper half; no normal becomes a mark or "none" by it.
      if (face != 0u && face < 0xFFFF0000u) {
        const uint32_t lower = face & 0xFFFFu;
        const uint32_t upper = face >> 16;
        const uint32_t kind = ours.words[at][1] < 0.f ? (std::min(upper, 0xFFFDu) | 1u) : std::max(upper & ~1u, lower == 0u ? 2u : 0u);
        face = lower | (kind << 16);
      }
      wrong += (handed.size() != ours.faces.size() || handed[at] != face ? 1u : 0u);
    }
    return Percent(wrong, ours.faces.size());
  };
  const double drawn_wrong = handed_wrong(faces_drawn);
  Check(!ours.faces.empty() && drawn_wrong <= 0.01, "S6 the rays' places bring the normal along, 0 where the place is not the draw's own",
        std::format("{:.4f} % of the picture otherwise", drawn_wrong));
  const double stored_wrong = handed_wrong(faces_stored);
  Check(!faces_stored.empty() && std::ranges::all_of(faces_stored, [](uint32_t face) { return face == 0; }) && stored_wrong > 5.0,
        "PLANTED places without the draws' words bring none, and that must be found", std::format("{:.3f} % of the picture otherwise", stored_wrong));
  rows_turned = 1.0 / 57.29577951;
  const Faces turned = JudgeFaces(plan, plain, Run(&frame, plan, Arm::OURS, rounds, false));
  rows_turned = 0.0;
  Check(turned.flat != 0 && Percent(turned.off, turned.flat) > 50.0, "PLANTED rows of a camera that has turned one degree must be found",
        std::format("{:.3f} % of {} off, {:.5f} rad in the mean", Percent(turned.off, turned.flat), turned.flat, turned.sum / std::max<size_t>(turned.flat, 1)));
  Check(judged.lost == 0 && judged.moving != 0, "S4 no moving pixel loses its motion", std::format("{} of {}; {} more lie under what stands at the same depth, drawn later", judged.lost, judged.moving, judged.covered));
  // A few edge pixels (at most 0.0016 % of the first five frames'): more is a draw or a pass over what moves.
  Check(judged.covered * 10000 <= judged.moving, "S4 hardly a moving pixel lies under what stands", std::format("{} of {}", judged.covered, judged.moving));
  Check(!ours.left_bound, "S5 nothing of ours is bound after the present");
  const Judged alone = JudgeArm(plan, plain, moving, moving);
  Check(alone.standing != 0 && Percent(alone.standing_own, alone.standing) < least, "PLANTED what stands never bound must be found",
        std::format("{:.3f} % of what stands", Percent(alone.standing_own, alone.standing)));
  if (ours.swaps == 0) {
    std::printf("  NOT RUN: PLANTED the pair from before a reader's pass bound again (no pass changed the pair here; --binding judges it)\n");
  } else {
    const Pictures stale = Run(&frame, plan, Arm::STALE, rounds, false);
    const Judged wrong = JudgeArm(plan, plain, moving, stale);
    Check(Percent(wrong.own, wrong.pixels) < least || wrong.lost != 0, "PLANTED the pair from before a reader's pass bound again must be found",
          std::format("{:.3f} %, {} moving pixels lost", Percent(wrong.own, wrong.pixels), wrong.lost));
  }
  if (!places.empty()) {
    std::vector<uint32_t> shaders(plain.owners.size());  // the pixel shader of each pixel's draw, 0 none
    std::ranges::transform(plain.owners, shaders.begin(), [&](uint32_t number) {
      const auto owner = plan.draws.find(static_cast<int>(number) - 1);
      return owner != plan.draws.end() ? owner->second.pixel_shader : 0u;
    });
    std::ofstream(places + "_shaders.bin", std::ios::binary).write(reinterpret_cast<const char*>(shaders.data()), static_cast<std::streamsize>(shaders.size() * 4));
    std::ofstream(places + "_drawn.bin", std::ios::binary).write(reinterpret_cast<const char*>(places_drawn.data()), static_cast<std::streamsize>(places_drawn.size() * 16));
    std::ofstream(places + "_stored.bin", std::ios::binary).write(reinterpret_cast<const char*>(places_stored.data()), static_cast<std::streamsize>(places_stored.size() * 16));
  }
  return failures;
}

}  // namespace surface_test

int main(int argc, char** argv) try {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  const auto option = [&](const char* name) -> std::string {
    const auto found = std::ranges::find(arguments, name);
    return (found == arguments.end() || found + 1 == arguments.end()) ? std::string() : *(found + 1);
  };
  if (!surface_test::OpenDevice()) {
    std::printf("no D3D11 device\n");
    return 2;
  }
  int code = 2;
  if (arguments.size() >= 2 && arguments[0] == "--patch") {
    code = surface_test::PatchAll(std::span(arguments).subspan(1));
  } else if (arguments.size() == 1 && arguments[0] == "--binding") {
    code = surface_test::Binding();
  } else if (const auto folder = option("--frame"); !folder.empty()) {
    const auto rounds = option("--rounds");
    const auto least = option("--least");
    code = surface_test::JudgeFrame(folder, (rounds.empty() ? 1 : std::stoi(rounds)), option("--places"), (least.empty() ? 98.0 : std::stod(least)),
                                     std::ranges::find(arguments, "--again") != arguments.end());
    if (code == 2 && failures == 0) return 2;
  } else {
    std::printf("surface_targets.exe --patch <folder>... | --binding | --frame <folder> [--rounds <n>] [--places <file>] [--least <percent>] [--again]\n");
    return 2;
  }
  std::printf("TW SURFACE TARGETS %s: %s (%d failures, %.1f GB at most)\n", arguments[0].c_str(), (code == 0 ? "PASS" : "FAILED"), failures, tw_test::PrivateGb(true));
  return code == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAIL %s\n", error.what());
  return 1;
}
