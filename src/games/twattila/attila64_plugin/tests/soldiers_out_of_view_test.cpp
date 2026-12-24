/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Soldiers outside the picture for the rays (soldiers_out_of_view.hpp and ../soldier_reach.hpp, as shipped). Without the
// game's file: how the reach shrinks and grows. With it: the game's own question about a soldier and its own planes test,
// run as they are in the file, for 20,000 made soldiers before three made cameras. The scene's sun shadow maps are a
// stand-in. Planted faults must break the proof.
// soldiers_out_of_view_test.exe [<the game's Linux executable> [dll <the plugin DLL> <variant>]]; exit code = failures, 77 =
// the game's part did not run.

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../../soldier_reach.hpp"
#include "../hooks.hpp"
#include "../tweaks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;
using soldiers_out_of_view::Answer;
using soldiers_out_of_view::Ball;
using soldiers_out_of_view::QuestionFn;
using soldiers_out_of_view::SceneQuestionFn;
using Vector = std::array<float, 3>;

constexpr uintptr_t QUESTION = 0xa56860;
constexpr uintptr_t SCENE_QUESTION = 0x30b5110;
constexpr uintptr_t MAIN_VIEW_TEST = 0x3303e10;
// The main view's planes as the game makes them: six planes, then what they were made of.
constexpr uintptr_t PLANES_MAKER = 0x30163b0;
using PlanesMakerFn = void(ATTILA64_GAME_CALL*)(void* planes, const float* eye, const float* view, const float* projection,
                                                float field_of_view, float aspect, float near_metres, float far_metres) noexcept;
constexpr size_t VIEW_PLANES = 0x150;
constexpr size_t SOLDIERS = 20000;
constexpr size_t THREADS = 8;
constexpr std::array<float, 4> REACHES = {50.f, 100.f, 200.f, 3000.f};
constexpr uint64_t MAIN_MARKS = 0xf << 8;        // the main view's own mark and the three beside it
constexpr uint64_t SHADOW_MARK = 1ull << 20;

// How the reach moves with the room (soldier_reach.hpp).
void TestReach() {
  using soldier_reach::Next;
  using soldier_reach::Room;
  soldier_reach::State state;
  Expect(Next(&state, 100.f, Room{}) == 100.f, "reach: an empty scene gives the setting at once");
  int frames = 0;
  while (frames < 1000 && Next(&state, 100.f, Room{.share = .9f}) > 0.f) ++frames;
  Expect(frames + 1 <= 14, "reach: always over 85 %: from 100 m to none within 14 frames");
  std::printf("  reach: always over 85 %%: none after %d frames\n", frames + 1);
  bool early = false;
  for (int frame = 0; frame < 59; ++frame) early = early || Next(&state, 100.f, Room{.share = .4f}) > 0.f;
  Expect(!early, "reach: it does not grow before 60 roomy frames");
  frames = 0;
  while (frames < 1000 && Next(&state, 100.f, Room{.share = .4f}) < 100.f) ++frames;
  Expect(frames + 1 == 50, "reach: then 2 m a frame, up to the setting");
  Expect(Next(&state, 100.f, Room{.share = .4f}) == 100.f, "reach: never above the setting");
  Expect(Next(&state, 100.f, Room{.share = .4f, .left_out = true}) == 0.f, "reach: a moving draw left out: none in the same frame");
  bool grew = false;
  for (int frame = 0; frame < 1000; ++frame) grew = grew || Next(&state, 100.f, Room{.share = .7f}) > 0.f;
  for (int frame = 0; frame < 1000; ++frame) grew = grew || Next(&state, 100.f, Room{.share = .4f, .total = .9f}) > 0.f;
  Expect(!grew, "reach: it never grows while the fullest limit is over 60 %, or the whole scene's over 85 %");
  Expect(Next(&state, 100.f, std::nullopt) == 0.f && Next(&state, 200.f, Room{}) == 200.f, "reach: none without the rays, the setting when they start");
  Expect(Next(&state, 50.f, Room{.share = .7f}) == 50.f, "reach: a new setting counts at once");
  Expect(Next(&state, 0.f, Room{}) == 0.f && state.setting == 0.f, "reach: Off is none");

  // Each limit alone fills the room, the other two far from full.
  constexpr soldier_reach::Load LIMITS = {.vertices = 100, .triangles = 200, .clusters = 50};
  constexpr std::array<soldier_reach::Load, 3> LOADS = {{
      {.vertices = 90, .triangles = 80, .clusters = 20},
      {.vertices = 40, .triangles = 180, .clusters = 20},
      {.vertices = 40, .triangles = 80, .clusters = 45},
  }};
  Expect(std::ranges::all_of(LOADS, [&](const soldier_reach::Load& load) {
           const float share = soldier_reach::FullestShare(load, LIMITS);
           soldier_reach::State full = {.setting = 100.f, .reach = 100.f};
           return share == .9f && Next(&full, 100.f, Room{.share = share}) == 80.f;
         }),
         "reach: the fullest of vertices, triangles and clusters counts, whichever it is");
}

struct Soldier {
  alignas(16) std::array<uint8_t, 0x2b0> bytes = {};
  alignas(16) std::array<uint8_t, 0x120> picture = {};
  bool in_shadow_map = false;
};
// The game's answer with what the caller keeps behind it.
using AnswerBytes = std::array<uint8_t, 0x38>;
struct Said {
  bool yes = false;
  AnswerBytes bytes = {};
  bool operator==(const Said&) const = default;
};

alignas(16) std::array<uint8_t, 0x700> scene = {};
alignas(16) std::array<uint8_t, 0x400> view = {};
alignas(16) std::array<uint8_t, 0x600> view_owner = {};
alignas(16) std::array<uint8_t, 0x400> display = {};
std::array<uint8_t, 0x100> battle = {};
std::array<uint8_t, 0x100> soldier_kind = {};
std::array<void*, 0x40> environment_table = {};
std::array<void*, 0x40> scene_table = {};
std::array<void*, 0x40> view_table = {};
std::array<std::array<void*, 0x40>, 3> mark_tables = {};
std::array<void**, 3> mark_objects = {};
void** environment = environment_table.data();
void*** environment_place = &environment;
std::vector<Soldier> soldiers;
Vector eye = {};
std::array<std::array<float, 4>, 6> planes = {};  // the game's; the inside is where a plane's value is above 0

ATTILA64_GAME_CALL void* MadeScene(void*) noexcept { return scene.data(); }
ATTILA64_GAME_CALL bool MadeOn(void*) noexcept { return true; }
template <uint32_t BIT>
ATTILA64_GAME_CALL uint32_t MadeMark(void*) noexcept {
  return BIT;
}
// The game's question for the main view, and in place of the sun shadow maps' part a map that holds every second soldier. His
// number is in the ball's radius (MakeSoldiers).
ATTILA64_GAME_CALL Answer* MadeSceneQuestion(Answer* answer, void* asked_scene, const Ball* ball, uint32_t flags,
                                             const Answer* parent, float shadow_length) noexcept {
  reinterpret_cast<SceneQuestionFn>(SCENE_QUESTION)(answer, asked_scene, ball, flags & ~1u, parent, shadow_length);
  if ((flags & 1u) != 0 && std::fmod(ball->radius * 64.f, 2.f) >= 1.f) {
    answer->shadow_maps[1] = soldiers_out_of_view::VIEW_INSIDE;
    answer->all_views = std::max<uint32_t>(answer->all_views, soldiers_out_of_view::VIEW_INSIDE);
    answer->view_marks |= SHADOW_MARK;
    answer->held_by_cascades = 1;
  }
  return answer;
}

void MakeGame() {
  At<void*>(display.data(), soldiers_out_of_view::DISPLAY_BATTLE) = battle.data();
  At<float>(display.data(), 0x3b0) = 150.f;  // where the soldiers' shadows end
  At<void*>(battle.data(), 0x58) = &environment_place;
  environment_table[0x190 / 8] = reinterpret_cast<void*>(&MadeScene);
  scene_table[0x118 / 8] = reinterpret_cast<void*>(&MadeSceneQuestion);
  At<void*>(scene.data(), 0) = scene_table.data();
  At<void*>(scene.data(), 0x518) = view.data();
  view_table[0x88 / 8] = reinterpret_cast<void*>(&MadeOn);
  view_table[0xb0 / 8] = reinterpret_cast<void*>(&MadeMark<8>);
  view_table[0x148 / 8] = reinterpret_cast<void*>(MAIN_VIEW_TEST);
  At<void*>(view.data(), 0) = view_table.data();
  At<void*>(view.data(), 0x78) = view_owner.data();
  mark_tables[0][0xb0 / 8] = reinterpret_cast<void*>(&MadeMark<9>);
  mark_tables[1][0xb0 / 8] = reinterpret_cast<void*>(&MadeMark<10>);
  mark_tables[2][0xb0 / 8] = reinterpret_cast<void*>(&MadeMark<11>);
  constexpr std::array<size_t, 3> OWNED = {0x528, 0x540, 0x538};
  for (size_t index = 0; index < OWNED.size(); ++index) {
    mark_objects[index] = mark_tables[index].data();
    At<void*>(view_owner.data(), OWNED[index]) = &mark_objects[index];
  }
}

void MakeSoldiers() {
  std::mt19937 random(1223);
  const auto between = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  soldiers.assign(SOLDIERS, {});
  for (Soldier& soldier : soldiers) {
    const Vector place = {between(-700.f, 700.f), between(-5.f, 40.f), between(-700.f, 700.f)};
    // 1 to 3 m in steps of 1/64 m: an odd step is one a sun shadow map holds.
    const auto steps = static_cast<uint32_t>(between(64.f, 192.f));
    soldier.in_shadow_map = (steps % 2) == 1;
    uint8_t* const at = soldier.bytes.data();
    At<void*>(at, 0x20) = soldier_kind.data();
    At<float>(at, soldiers_out_of_view::SOLDIER_RADIUS) = static_cast<float>(steps) / 64.f;
    for (size_t axis = 0; axis < 3; ++axis) {
      At<float>(at, soldiers_out_of_view::SOLDIER_CENTRE[axis]) = place[axis];
      At<float>(soldier.picture.data(), 0xb0 + (4 * axis)) = place[axis];
    }
    At<uint32_t>(soldier.picture.data(), 0xc) = ((random() % 4) == 0) ? 1 : 2;  // small in the picture: no shadow far away
    if ((random() % 16) == 0) {
      At<uint8_t>(soldier.picture.data(), soldiers_out_of_view::PICTURE_FLAGS) = soldiers_out_of_view::PICTURE_FLAT;
    }
  }
}

Vector Cross(const Vector& a, const Vector& b) {
  return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
}
float Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Vector Unit(const Vector& a) {
  const float length = std::sqrt(Dot(a, a));
  return {a[0] / length, a[1] / length, a[2] / length};
}

struct Camera {
  Vector place = {};
  Vector forward = {};
  float half_height = 0.f;  // of the picture at 1 m
};
constexpr std::array<Camera, 3> CAMERAS = {{
    {.place = {0.f, 3.f, 0.f}, .forward = {1.f, -.05f, .2f}, .half_height = .4f},
    {.place = {-150.f, 90.f, 40.f}, .forward = {.4f, -.8f, -.5f}, .half_height = .55f},
    {.place = {420.f, 12.f, -300.f}, .forward = {-.3f, -.1f, 1.f}, .half_height = .15f},
}};
void SetCamera(const Camera& camera) {
  constexpr float NEAR_METRES = 1.f;
  constexpr float FAR_METRES = 13000.f;
  constexpr float WIDE = 16.f / 9.f;
  eye = camera.place;
  const Vector forward = Unit(camera.forward);
  const Vector right = Unit(Cross({0.f, 1.f, 0.f}, forward));
  const Vector up = Cross(forward, right);
  const auto side = [&](const Vector& across, float half) {
    return Unit({(forward[0] * half) + across[0], (forward[1] * half) + across[1], (forward[2] * half) + across[2]});
  };
  const auto minus = [](const Vector& a) { return Vector{-a[0], -a[1], -a[2]}; };
  const std::array<Vector, 6> normals = {
      side(right, camera.half_height * WIDE), side(minus(right), camera.half_height * WIDE),
      side(up, camera.half_height), side(minus(up), camera.half_height), forward, minus(forward),
  };
  using Matrix = std::array<std::array<float, 4>, 4>;
  const auto row = [](const Vector& axis) { return std::array<float, 4>{axis[0], axis[1], axis[2], -Dot(axis, eye)}; };
  const Matrix to_view = {{row(right), row(up), row(forward), {0.f, 0.f, 0.f, 1.f}}};
  constexpr float DEPTH = FAR_METRES / (FAR_METRES - NEAR_METRES);
  const Matrix projection = {{{1.f / (camera.half_height * WIDE)}, {0.f, 1.f / camera.half_height}, {0.f, 0.f, DEPTH, -NEAR_METRES * DEPTH},
                              {0.f, 0.f, 1.f, 0.f}}};
  reinterpret_cast<PlanesMakerFn>(PLANES_MAKER)(view.data() + VIEW_PLANES, eye.data(), to_view[0].data(), projection[0].data(),
                                                2.f * std::atan(camera.half_height), WIDE, NEAR_METRES, FAR_METRES);
  std::memcpy(planes.data(), view.data() + VIEW_PLANES, sizeof(planes));
  // Ours from the same camera: a plane's value is the distance in metres (its normal is one long), so a reach in metres can be
  // added to a ball's radius, and the inside is the same side.
  bool in_metres = true;
  for (size_t index = 0; index < normals.size(); ++index) {
    const float from_eye = (index == 4) ? -NEAR_METRES : ((index == 5) ? FAR_METRES : 0.f);
    in_metres = in_metres && std::ranges::any_of(planes, [&](const std::array<float, 4>& plane) {
      const Vector normal = {plane[0], plane[1], plane[2]};
      return std::abs(std::sqrt(Dot(normal, normal)) - 1.f) < .0001f && Dot(normal, normals[index]) > .9999f
             && std::abs(Dot(normal, eye) + plane[3] - from_eye) < std::max(.05f, .01f * std::abs(from_eye));
    });
  }
  Expect(in_metres, "the game's six planes are the camera's, their values are metres, and the inside is above 0");
  if (!in_metres) {
    for (const auto& plane : planes) std::printf("  plane %f %f %f %f, at the eye %f\n", plane[0], plane[1], plane[2], plane[3],
                                                 Dot({plane[0], plane[1], plane[2]}, eye) + plane[3]);
  }
}
// The proof's own test: a ball is out when it lies wholly behind one of the six planes.
bool Holds(Soldier* soldier, float reach) {
  const float radius = At<float>(soldier->bytes.data(), soldiers_out_of_view::SOLDIER_RADIUS) + reach;
  return std::ranges::all_of(planes, [&](const std::array<float, 4>& plane) {
    float value = 0.f;
    for (size_t axis = 0; axis < 3; ++axis) {
      value += plane[axis] * At<float>(soldier->bytes.data(), soldiers_out_of_view::SOLDIER_CENTRE[axis]);
    }
    return value + plane[3] > -radius;
  });
}

template <typename Question>
Said Ask(const Question& question, Soldier* soldier) {
  Said said;
  said.bytes.fill(0xcd);  // what the caller's stack held
  said.yes = question(display.data(), soldier->bytes.data(), soldier->picture.data(), eye.data(), said.bytes.data());
  return said;
}

const auto GAME = reinterpret_cast<QuestionFn>(QUESTION);

struct Proof {
  size_t wrong = 0;
  size_t seen = 0;     // by the game's main view
  size_t added = 0;    // from outside it
  size_t shadowed = 0;  // of the added, those a shadow map held already
};
// Every soldier before the camera set, against the game's own answer. `game`: the answers without the hook.
template <typename Question>
Proof Prove(const Question& question, const std::vector<Said>& game, float reach) {
  Proof proof;
  for (size_t index = 0; index < soldiers.size(); ++index) {
    Soldier& soldier = soldiers[index];
    const Said& before = game[index];
    const Said after = Ask(question, &soldier);
    const bool flat = At<uint8_t>(soldier.picture.data(), soldiers_out_of_view::PICTURE_FLAGS) != 0;
    const bool seen = !flat && Holds(&soldier, 0.f);
    const bool added = !flat && !seen && Holds(&soldier, reach);
    Said expected = before;
    auto& answer = *reinterpret_cast<Answer*>(expected.bytes.data());
    answer.added = added ? soldiers_out_of_view::ADDED : 0;
    if (added) {
      expected.yes = true;
      answer.all_views = 2;
      answer.main_view = 2;
      answer.view_marks |= MAIN_MARKS;
      if (!before.yes) expected.bytes[0x31] = 0;
    }
    proof.wrong += (after == expected) ? 0 : 1;
    proof.seen += seen ? 1 : 0;
    proof.added += added ? 1 : 0;
    proof.shadowed += (added && before.yes) ? 1 : 0;
  }
  return proof;
}
std::vector<Said> AskGame() {
  std::vector<Said> game;
  game.reserve(soldiers.size());
  for (Soldier& soldier : soldiers) game.push_back(Ask(GAME, &soldier));
  return game;
}

// The proof's own reading of the game's answers, before anything of ours runs.
bool GameAsRead(const std::vector<Said>& game) {
  for (size_t index = 0; index < soldiers.size(); ++index) {
    Soldier& soldier = soldiers[index];
    const auto& answer = *reinterpret_cast<const Answer*>(game[index].bytes.data());
    if (At<uint8_t>(soldier.picture.data(), soldiers_out_of_view::PICTURE_FLAGS) != 0) {
      if (game[index].yes) return false;
      continue;
    }
    const bool seen = Holds(&soldier, 0.f);
    if ((answer.main_view == soldiers_out_of_view::VIEW_OUTSIDE) == seen) return false;
    if (answer.main_view == soldiers_out_of_view::VIEW_NOT_ASKED) return false;
    if (((answer.view_marks & SHADOW_MARK) != 0) && !soldier.in_shadow_map) return false;
    if (game[index].yes != (seen || (answer.view_marks & SHADOW_MARK) != 0)) return false;
    if ((answer.view_marks & MAIN_MARKS) != (seen ? MAIN_MARKS : 0)) return false;
  }
  return true;
}

void TestGame() {
  size_t fault_not_grown = 0;
  size_t fault_only_no = 0;
  for (const Camera& camera : CAMERAS) {
    SetCamera(camera);
    const std::vector<Said> game = AskGame();
    Expect(GameAsRead(game), "the game's own answers: seen by the planes test, held by the made shadow map, or dropped");
    for (const float reach : REACHES) {
      const auto ours = [reach](void* asked_display, void* soldier, void* picture, const float* place, uint8_t* answer) {
        return soldiers_out_of_view::Run(GAME, asked_display, soldier, picture, place, answer, reach);
      };
      const Proof proof = Prove(ours, game, reach);
      std::printf("  camera at %.0f %.0f %.0f, reach %.0f m: %zu seen, %zu added (%zu of them in a shadow map), %zu wrong\n", camera.place[0],
                  camera.place[1], camera.place[2], reach, proof.seen, proof.added, proof.shadowed, proof.wrong);
      Expect(proof.wrong == 0, "within the reach a soldier counts as in the main view, and every other answer is the game's, bit for bit");
      Expect(proof.seen > 100 && proof.shadowed > 100 && proof.added > proof.shadowed + 100, "the cameras hold each kind of soldier");

      fault_not_grown += Prove([](void* asked_display, void* soldier, void* picture, const float* place, uint8_t* answer) {
                           return soldiers_out_of_view::Run(GAME, asked_display, soldier, picture, place, answer, 0.f);
                         }, game, reach).wrong;
      fault_only_no += Prove([reach](void* asked_display, void* soldier, void* picture, const float* place, uint8_t* answer) {
                         if (!GAME(asked_display, soldier, picture, place, answer)) {
                           return soldiers_out_of_view::Run(GAME, asked_display, soldier, picture, place, answer, reach);
                         }
                         reinterpret_cast<Answer*>(answer)->added = 0;
                         return true;
                       }, game, reach).wrong;

      // The game asks from several threads at once.
      std::array<std::vector<Said>, THREADS> answers;
      {
        std::vector<std::jthread> threads;
        for (std::vector<Said>& mine : answers) {
          threads.emplace_back([&mine, &ours] {
            for (Soldier& soldier : soldiers) mine.push_back(Ask(ours, &soldier));
          });
        }
      }
      Expect(std::ranges::all_of(answers, [&](const auto& mine) { return mine == answers[0]; })
                 && answers[0][0] == Ask(ours, &soldiers[0]),
             "eight threads at once get the same answers");
    }
  }
  std::printf("  planted faults: a ball that is not grown: %zu wrong; asked only where the game said no: %zu wrong\n", fault_not_grown,
              fault_only_no);
  Expect(fault_not_grown > 0, "a planted fault, the second ball not grown, breaks the proof");
  Expect(fault_only_no > 0, "a planted fault, asking only where the game said no, breaks the proof");
}

void TestCodeCheck() {
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  Expect(soldiers_out_of_view::CheckGameCode(api), "the game's code is as read");
  bool caught = true;
  for (const battle_step::CodeRange& range : soldiers_out_of_view::CODE_RANGES) {
    for (const uint32_t offset : {0u, range.length - 1}) {
      auto* const at = reinterpret_cast<uint8_t*>(uintptr_t{range.address} + offset);
      *at ^= 1;
      caught = caught && !soldiers_out_of_view::CheckGameCode(api);
      *at ^= 1;
    }
  }
  Expect(caught, "a changed first or last byte of any code range is found");
}

// The fade's handler on a made frame of the game's drawing function: an added soldier behind the camera counts as far away,
// every other keeps his distance, and nothing else changes.
void TestFade() {
  struct alignas(16) Frame {
    trampoline::MidContext context = {};
    std::array<uint8_t, trampoline::RED_ZONE + soldiers_out_of_view::DRAW_ANSWER + sizeof(Answer)> stack = {};
  };
  static_assert(offsetof(Frame, stack) == sizeof(trampoline::MidContext));
  constexpr std::array<std::pair<uint32_t, uint32_t>, 4> ANSWERS = {{
      {soldiers_out_of_view::VIEW_INSIDE, 0},
      {soldiers_out_of_view::VIEW_INSIDE, 0xcdcdcdcd},
      {soldiers_out_of_view::VIEW_NOT_ASKED, soldiers_out_of_view::ADDED},
      {soldiers_out_of_view::VIEW_INSIDE, soldiers_out_of_view::ADDED},
  }};  // the main view's answer, the mark
  first_call_logged[LABEL_SOLDIER_FADE] = true;  // no loader here
  bool right = true;
  for (const bool on : {false, true}) {
    for (const auto& [main_view, mark] : ANSWERS) {
      Frame frame;
      frame.context.xmm[1].fill(0x5a);
      At<float>(frame.context.xmm[1].data(), 0) = -30.f;
      auto& answer = *reinterpret_cast<Answer*>(frame.stack.data() + trampoline::RED_ZONE + soldiers_out_of_view::DRAW_ANSWER);
      answer.main_view = main_view;
      answer.added = mark;
      Frame expected = frame;
      if (on && main_view == soldiers_out_of_view::VIEW_INSIDE && mark == soldiers_out_of_view::ADDED) {
        At<float>(expected.context.xmm[1].data(), 0) = soldiers_out_of_view::NOT_NEAR_METRES;
      }
      soldiers_out_of_view::state.on = on;
      SoldierFadeHandler(&frame.context);
      right = right && std::memcmp(&frame, &expected, sizeof(trampoline::MidContext) + frame.stack.size()) == 0;
    }
  }
  soldiers_out_of_view::state.on = false;
  Expect(right, "the fade: only an added soldier counts as far away, and only while the row runs");
}

// The game's own fade, from its hooked step to where it holds the opacity, in a made frame of its drawing function (the
// frame's places: the fade's start at 0x50, the answer at DRAW_ANSWER). `distance`: along the view, less the soldier's size.
constexpr uintptr_t FADE_END = 0xa56ff0;
__attribute__((naked)) float GameFade(float /*distance*/, float /*length*/, uint32_t /*main_view*/, uint32_t /*mark*/) {
  __asm__(
      ".intel_syntax noprefix\n"
      "push rbp\n push r13\n push rbx\n mov rbx, rsp\n sub rsp, 0x800\n"
      "mov dword ptr [rsp + 0x50], 0\n mov dword ptr [rsp + 0x2c4], r8d\n mov dword ptr [rsp + 0x2dc], r9d\n"
      "movaps xmm2, xmm0\n movaps xmm0, xmm1\n movaps xmm1, xmm2\n mov eax, 0x3f800000\n movd xmm5, eax\n"
      "mov r11d, 0xa56ec0\n jmp r11\n"
      ".att_syntax\n");
}
__attribute__((naked)) void GameFadeEnd() {
  __asm__(
      ".intel_syntax noprefix\n"
      "movss xmm0, dword ptr [rsp + 0x50]\n mov rsp, rbx\n pop rbx\n pop r13\n pop rbp\n ret\n"
      ".att_syntax\n");
}
// The opacity of an added soldier behind the camera, and whether every other one is as the game has it: gone behind the
// camera, half within the fade, whole past it.
struct Faded {
  float added = -1.f;
  bool others = false;
};
Faded AskFade() {
  using soldiers_out_of_view::ADDED;
  using soldiers_out_of_view::VIEW_INSIDE;
  using soldiers_out_of_view::VIEW_OUTSIDE;
  auto* const end = reinterpret_cast<uint8_t*>(FADE_END);
  std::array<uint8_t, 12> game = {};  // what WriteJump overwrites
  std::memcpy(game.data(), end, game.size());
  WriteJump(FADE_END, reinterpret_cast<void*>(&GameFadeEnd));
  FlushInstructionCache(GetCurrentProcess(), end, game.size());
  const Faded faded = {
      .added = GameFade(-30.f, .4f, VIEW_INSIDE, ADDED),
      .others = GameFade(-30.f, .4f, VIEW_INSIDE, 0) == 0.f && GameFade(-30.f, .4f, VIEW_OUTSIDE, ADDED) == 0.f
                && GameFade(.2f, .4f, VIEW_INSIDE, 0) == .5f && GameFade(5.f, .4f, VIEW_INSIDE, 0) == 1.f,
  };
  std::memcpy(end, game.data(), game.size());
  FlushInstructionCache(GetCurrentProcess(), end, game.size());
  return faded;
}

double Nanoseconds() {
  constexpr int ROUNDS = 40;
  std::array<double, ROUNDS> rounds = {};
  size_t yes = 0;
  for (double& round : rounds) {
    const auto start = std::chrono::steady_clock::now();
    for (Soldier& soldier : soldiers) yes += Ask(GAME, &soldier).yes ? 1 : 0;
    round = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / SOLDIERS;
  }
  std::ranges::sort(rounds);
  return (yes == 0) ? 0. : rounds[ROUNDS / 2];
}

// The built DLL on the game's image.
struct DllCase {
  std::wstring_view name;
  const wchar_t* row_key = nullptr;
  uint32_t changed_byte = 0;  // before the init
  uint32_t changed_late = 0;  // between the init and the game's start
  bool row_in = true;
  bool runs = true;
};
constexpr std::array<DllCase, 6> DLL_CASES = {{
    {.name = L"on"},
    {.name = L"row-off", .row_key = L"0", .row_in = false, .runs = false},
    {.name = L"code", .changed_byte = 0x3152501, .row_in = false, .runs = false},
    {.name = L"site", .changed_byte = QUESTION + 1, .row_in = false, .runs = false},
    {.name = L"fade-site", .changed_byte = SITES[LABEL_SOLDIER_FADE].address + 1, .row_in = false, .runs = false},
    {.name = L"code-late", .changed_late = 0x3152501, .runs = false},
}};

int TestDll(const wchar_t* dll_path, std::wstring_view variant) {
  const auto found = std::ranges::find(DLL_CASES, variant, &DllCase::name);
  if (found == DLL_CASES.end()) {
    std::printf("FAIL: no such variant\n");
    return 1;
  }
  const DllCase& test = *found;
  SetCamera(CAMERAS[0]);
  const std::vector<Said> game = AskGame();
  const double before = Nanoseconds();

  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  const std::wstring ini = std::wstring(exe.data(), std::wstring_view(exe.data()).rfind(L'\\') + 1) + L"ReShade.ini";
  DeleteFileW(ini.c_str());
  if (test.row_key != nullptr) {
    WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_SOLDIERS_OUT_OF_VIEW], test.row_key, ini.c_str());
  }
  WriteTweakObjects();
  WriteLoaderGuards();
  const auto flip = [](uint32_t address) {
    if (address != 0) *reinterpret_cast<uint8_t*>(uintptr_t{address}) ^= 1;
  };
  flip(test.changed_byte);
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  const int result = plugin.init(&api);
  DeleteFileW(ini.c_str());
  constexpr uint32_t ROW = RowBit(ROW_SOLDIERS_OUT_OF_VIEW);
  Expect(result == 0 && ((plugin.block->rows_applied & ROW) != 0) == test.row_in && ((plugin.block->rows_refused & ROW) != 0) == !test.row_in,
         "DLL: the row is in, or refused");
  flip(test.changed_late);
  plugin.game_started(&api);
  flip(test.changed_byte);
  flip(test.changed_late);
  Expect((*reinterpret_cast<const uint8_t*>(QUESTION) == 0xe9) == test.row_in
             && (*reinterpret_cast<const uint8_t*>(uintptr_t{SITES[LABEL_SOLDIER_FADE].address}) == 0xe9) == test.row_in,
         "DLL: the hooks are in, or the sites are the game's");
  Expect(Logged("renodx_attila64: soldiers out of view: ready") == test.runs
             && Logged("soldiers out of view: game code differs (0x3152400+0x28b)") == (test.changed_byte == 0x3152501 || test.changed_late != 0),
         "DLL: the row's line at the game's start");
  Expect(((plugin.block->rows_changed.load() & ROW) != 0) == (test.changed_late != 0),
         "DLL: code changed after the init takes the row out of the add-on's offer");

  constexpr uint32_t REACH_BIT = 1u << SCALE_SOLDIER_REACH;
  Expect((plugin.block->scales_active.load() & REACH_BIT) == 0 && plugin.block->scales[SCALE_SOLDIER_REACH].load() == 0.f,
         "DLL: no reach without the add-on");
  Expect(AskGame() == game, "DLL: without a reach every answer is the game's, bit for bit");
  const Faded unreached = AskFade();
  Expect(unreached.added == 0.f && unreached.others, "DLL: without a reach the fade is the game's");
  const double clear = Nanoseconds();
  plugin.block->scales[SCALE_SOLDIER_REACH].store(100.f);
  plugin.block->scales_active.fetch_or(REACH_BIT);
  if (test.runs) {
    const Proof proof = Prove(GAME, game, 100.f);
    Expect(proof.wrong == 0 && proof.added > 100, "DLL: with a reach of 100 m the soldiers around the view count as in it");
  } else {
    Expect(AskGame() == game, "DLL: with a reach, but without the row, every answer is the game's");
  }
  const Faded reached = AskFade();
  Expect(reached.added == (test.runs ? 1.f : 0.f) && reached.others,
         "DLL: the game's fade keeps an added soldier behind the camera whole, and is the game's for every other");
  std::printf("  a question: %.1f ns without the plugin, %.1f with it and no reach, %.1f with 100 m\n", before, clear, Nanoseconds());
  plugin.block->scales_active.fetch_and(~REACH_BIT);
  Expect(AskGame() == game, "DLL: the reach taken back: the game's answers");
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  WerSetFlags(WER_FAULT_REPORTING_NO_UI);
  TestReach();
  if (argc < 2) {
    std::printf("SKIPPED: the game's part of soldiers_out_of_view_test needs the game's Linux executable\n%s: %d checks, %d failure(s)\n",
                ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
    return (failures == 0) ? EXIT_SKIPPED : failures;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  MakeGame();
  MakeSoldiers();
  if (argc > 4 && std::wstring_view(argv[2]) == L"dll") return TestDll(argv[3], argv[4]);
  TestCodeCheck();
  TestFade();
  TestGame();
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
