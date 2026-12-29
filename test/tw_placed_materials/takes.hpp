/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Included by tests.cpp alone, in the middle of its own names.
//
// A recording of the scene's materials and its play without the scene (rt_d3d12.hpp's recorder and player): the made-up add-on of tests.cpp
// runs, the helper records it, and for each recorded frame the rays that were asked and all that they read then go into <take>\asks.bin. The
// player gets the same rays at the same frames, in a process of its own once this one's textures and handles are gone.
//   placed_materials.exe <cso> take_record <kind> <folder>       records <folder>\frame_<n>. Kinds:
//     whole    six frames, with everything that a take must carry: kept things that no frame draws, one of them a blend while a new blend comes
//              (it would take the first place), one that is fading; new meshes in the first frame and in the last; a fading leaf; a rock; a frame
//              without a placed draw; the ground's levels drawn anew in each frame, and once new ones under a new number.
//     still    four frames that capture nothing (a resident's reset must find the same meshes), nothing fades; the first one draws nothing.
//     restart  still's, but the add-on's number of its buffers changes in the third: the recorder must say that the take is incomplete.
//     no_memory  still's, but the last one gets no memory for the materials' pools: the same.
//     moving   six frames of draws that move, each frame's in another order, one of them a blend: beside a placed one and alone; the third frame has no
//              materials at all (what stands keeps its own); in the fifth a mesh that stood without its corners' values gets them.
//   placed_materials.exe <cso> take_play <take> <helper> [frame]  the helper's player once for each asked frame (or the one named, from 0 on). Bar,
//     written before the first run: every byte of every answer as it was recorded, but the words of Named.
//     RENODX_TW_PLAY_FRAME_OFFSET: the rays are asked for that many frames later.
//     RENODX_TW_TEST_MATERIAL_POOLS=<the take's last frame>: the play must fail, "ran without the recorded hits' materials".
//   placed_materials.exe <cso> take_resident <take> <helper> <control folder>  the resident: two dumps, each after a reset, the first one two frames
//     long. Bar: the rays of the first frame read the same in both, and neither needed a full reload. The helper: run.ps1's planted one, a
//     resident refuses the rays' test switch.
// Exit code 1: an answer differs, 3: something else went wrong.

struct TakeAsk {
  uint32_t frame = 0;
  uint32_t decoded = 0;
  uint32_t ring_first = 0;  // HitReadBlock's
  std::vector<helper::HitReadRay> rays;
  std::vector<uint8_t> answers;  // HitReadAnswer or HitReadDecoded, one a ray
};
constexpr const char* TAKE_ASKS = "asks.bin";
constexpr uint32_t NO_MEMORY_FROM = 1500;  // no_memory's last recorded frame; the scene starts at 1000

[[nodiscard]] size_t AnswerBytes(const TakeAsk& ask) { return ask.rays.size() * (ask.decoded != 0 ? sizeof(helper::HitReadDecoded) : sizeof(helper::HitReadAnswer)); }

std::vector<TakeAsk> ReadAsks(const std::filesystem::path& take) {
  std::ifstream file(take / TAKE_ASKS, std::ios::binary);
  std::vector<TakeAsk> asks;
  for (std::array<uint32_t, 4> head = {}; file.read(reinterpret_cast<char*>(head.data()), sizeof(head));) {
    TakeAsk& ask = asks.emplace_back(TakeAsk{.frame = head[0], .decoded = head[1], .ring_first = head[2]});
    ask.rays.resize(head[3]);
    ask.answers.resize(AnswerBytes(ask));
    file.read(reinterpret_cast<char*>(ask.rays.data()), static_cast<std::streamsize>(std::as_bytes(std::span(ask.rays)).size()));
    if (!file.read(reinterpret_cast<char*>(ask.answers.data()), static_cast<std::streamsize>(ask.answers.size()))) End("asks.bin is cut off");
  }
  if (asks.empty()) End("no asks.bin in the take");
  return asks;
}

std::string TextOf(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

int RecordTake(Scene* scene, const std::filesystem::path& shaders, std::string_view kind, const std::filesystem::path& folder) {
  constexpr uint32_t WAIT_FRAMES = 3000;
  constexpr uint32_t CALM_FRAMES = 60;  // before the take: nothing on its way that a snapshot cannot hold
  constexpr float OUT_OF_VIEW = 300.f;
  constexpr size_t OPAQUE_RAYS = 20;
  constexpr uint32_t ALL_ADD = 0b001'001'001'001'001'001;
  constexpr uint32_t SHOWN_TILES = 8;
  const bool whole = kind == "whole";
  const bool moves = kind == "moving";
  Mesh shed = {.key = 103, .seed = 4};
  const Draw shed_draw = {.mesh = &shed, .textures = 80, .constants = 81, .copies = {MakeCopy(700.f, 100.f, 80), MakeCopy(700.f, 160.f, 81)}};
  if (moves) {
    scene->asks_materials = false;
    if (!scene->Trace({&shed_draw, 1}, SHOWN_TILES)) End(std::format("the shed was not traced: {}", bridge_api::bridge.status));
    ++scene->frame;
    scene->asks_materials = true;
  }
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  Ground ground;
  ground.Make(scene);
  ground.request.join = 1;
  ground.request.blends = UINT32_MAX;
  ground.SetConstants(true, false);
  scene->before_request = [&] {
    ground.Give(scene);
    scene->surfaces.SetRockBlends(std::vector<uint32_t>(scene->surfaces.RockKeys().size(), ALL_ADD));
  };
  // Other levels in the same textures, as each frame of the game draws them.
  const auto draw_ground = [&](uint32_t seed) {
    std::vector<uint16_t> level(size_t{Ground::SIDE} * Ground::SIDE * 4);
    for (uint32_t sum = 0; sum < ground.request.sums.size(); ++sum) {
      for (uint32_t slice = 0; slice < Ground::SLICES; ++slice) {
        for (uint32_t at = 0; at < level.size(); ++at) {
          level[at] = DirectX::PackedVector::XMConvertFloatToHalf(0.2f + (0.0006f * static_cast<float>(Noise((seed * 7919u) + (sum * 104729u) + (slice * 1299709u) + at) % 1000u)));
        }
        scene->context->UpdateSubresource(ground.request.sums[sum], slice, nullptr, level.data(), Ground::SIDE * 8, 0);
      }
    }
  };

  const auto writer_case = [&](uint32_t kept_bits, uint32_t form, const decode_bench::Run& run, const std::vector<std::pair<size_t, float>>& words) {
    for (const auto& writer : material::WRITER_FORMS) {
      auto one = std::make_unique<WriterCase>();
      one->own_words = words;
      std::string error;
      if ((writer.form & kept_bits) != form || !one->Make(&bench, shaders, writer, run, {}, &error) || one->shader.cut_before) continue;
      if (run.dissolves && !one->shader.variables.contains("g_dissolve_enable")) continue;
      return one;
    }
    End("the game's shaders lack a writer that the take needs");
  };
  const decode_bench::Run& dissolving = *std::ranges::find_if(decode_bench::RUNS, &decode_bench::Run::dissolves);
  const auto leaf = writer_case(MATERIAL_KIND | MATERIAL_CUTS | MATERIAL_UNLIT, MATERIAL_KIND_RIGID | MATERIAL_CUTS, dissolving, {{RIGID_FADE_WORD, 650.5f}});
  GiveMask(leaf.get(), maps);
  leaf->given.mask &= ~bridge_api::RT_MASK_REWRITTEN;  // its micromaps are baked
  leaf->copy.rows[0][3] += OUT_OF_VIEW;
  const auto rock = writer_case(MATERIAL_KIND, MATERIAL_KIND_ROCK, decode_bench::RUNS[0], {});
  const auto some_rays = [](const WriterCase& of, float along, size_t step) {
    std::vector<helper::HitReadRay> rays;
    const auto all = of.Rays();
    for (size_t ray = 0; ray < all.size(); ray += step) {
      rays.push_back(all[ray]);
      rays.back().origin[0] += along;
    }
    return rays;
  };
  const auto leaf_rays = some_rays(*leaf, OUT_OF_VIEW, 9);
  const auto rock_rays = some_rays(*rock, 0.f, 9);

  Mesh house = {.key = 100, .seed = 1};
  Mesh barn = {.key = 101, .blend = true, .seed = 2};
  Mesh new_barn = {.key = 102, .blend = true, .seed = 3};
  Mesh leaf_mesh = {.key = 104, .given = &leaf->given};
  Mesh rock_mesh = {.key = 105, .given = &rock->given};
  const auto copies = [](float x, uint32_t seed) { return std::vector{MakeCopy(x, 100.f, seed), MakeCopy(x, 160.f, seed + 1)}; };
  const auto house_at = [&](float x, uint32_t seed) { return Draw{.mesh = &house, .textures = seed, .constants = seed + 9, .copies = copies(x, seed)}; };
  const auto barn_at = [&](float x, uint32_t seed) { return Draw{.mesh = &barn, .textures = seed, .constants = seed + 5, .copies = copies(x, seed)}; };
  Copy whole_leaf = leaf->copy;
  whole_leaf.words[RIGID_FADE_WORD / 4][RIGID_FADE_WORD % 4] = std::bit_cast<uint32_t>(1000.5f);

  std::vector<std::pair<Rows, uint32_t>> stands;  // each copy's rows and a triangle of it
  const auto trace = [&](const std::vector<Draw>& draws, std::vector<helper::HitReadRay> rays, bool decoded) {
    for (const Draw& draw : draws) {
      for (const Copy& copy : draw.copies) {
        if (draw.mesh->given == nullptr && std::ranges::find(stands, copy.rows, &std::pair<Rows, uint32_t>::first) == stands.end()) stands.emplace_back(copy.rows, static_cast<uint32_t>(stands.size() * 3 % 8));
      }
    }
    // As rt_core.hpp KeepMasks' walk: what stands holds its textures, drawn or not.
    for (const Mesh* mesh : {&house, &barn, &new_barn, &shed, &leaf_mesh, &rock_mesh}) {
      for (const uint32_t held : mesh->held.materials) {
        if (!scene->surfaces.KeepAll(held)) End("a held texture is gone");
      }
    }
    // Its draws come first: the houses' bind their own.
    if (!draws.empty() && draws.front().mesh->given != nullptr) (draws.front().mesh == &rock_mesh ? rock : leaf)->DrawGame(scene, &bench, maps, nullptr, nullptr);
    for (const auto& [rows, triangle] : stands) {
      if (!decoded) rays.push_back(Scene::RayOnto(rows, triangle));
    }
    TakeAsk ask = {.frame = scene->frame, .decoded = decoded ? 1u : 0u, .rays = std::move(rays)};
    scene->Ask(ask.rays, 0u, decoded);
    if (!scene->Trace(draws, SHOWN_TILES)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
    const auto answers = scene->Answers(ask.rays.size());
    ask.ring_first = scene->RingFirst();
    ask.answers.resize(AnswerBytes(ask));
    std::memcpy(ask.answers.data(), answers.data(), ask.answers.size());
    ++scene->frame;
    return ask;
  };
  const auto decoded_of = [](const TakeAsk& ask) {
    std::vector<helper::HitReadDecoded> decoded(ask.rays.size());
    std::memcpy(decoded.data(), ask.answers.data(), ask.answers.size());
    return decoded;
  };
  const auto missing = [](const helper::HitReadDecoded& answer) { return (answer.state & helper::HIT_READ_MISSING) != 0; };

  // Before the take. The houses once, then as often as their textures need; the rock's too, so that its own come along.
  Ground::Cast cast = Ground::Rays();
  for (uint32_t frame = 0;; ++frame) {
    if (frame == WAIT_FRAMES) End("the ground's or the rock's textures never came");
    const auto rocks = decoded_of(trace({{.mesh = &rock_mesh, .copies = {rock->copy}}}, rock_rays, true));
    const auto grounds = decoded_of(trace({house_at(300.f, 10), barn_at(500.f, 30)}, cast.rays, true));
    if (std::ranges::none_of(rocks, missing) && std::ranges::none_of(grounds, missing) && std::atomic_ref(bridge_api::bridge.shared->rt_ground_held).load(std::memory_order_acquire) == 1) break;
    Sleep(5);
  }
  if (whole) {
    scene->micromaps = true;
    for (uint32_t frame = 0;; ++frame) {
      if (frame == WAIT_FRAMES) End("the leaf's micromaps never came");
      const auto answers = decoded_of(trace({{.mesh = &leaf_mesh, .copies = {whole_leaf}}}, some_rays(*leaf, OUT_OF_VIEW, 1), true));
      const auto opaque = std::ranges::count_if(answers, [](const auto& answer) { return answer.met_numbers == helper::HIT_READ_NUMBERS && (answer.state & helper::HIT_READ_ASKED) == 0; });
      if (static_cast<size_t>(opaque) >= OPAQUE_RAYS && std::ranges::none_of(answers, missing)) break;
      Sleep(5);
    }
  } else {
    trace({house_at(400.f, 20)}, {}, false);  // where the take draws it again
  }
  const std::vector<Draw> before = whole ? std::vector<Draw>{{.mesh = &leaf_mesh, .copies = {leaf->copy}}} : std::vector<Draw>{house_at(400.f, 20)};
  constexpr uint32_t STILL_FRAMES = 4;
  const bool no_memory = kind == "no_memory";
  for (uint32_t frame = 0; frame < CALM_FRAMES || (no_memory && scene->frame + STILL_FRAMES <= NO_MEMORY_FROM); ++frame) {
    trace(before, {}, false);
    Sleep(5);
  }
  if (no_memory && scene->frame + STILL_FRAMES != NO_MEMORY_FROM + 1) End("the textures came too late for no_memory's frame");

  struct Step {
    std::vector<Draw> draws;
    std::vector<helper::HitReadRay> rays;
    bool decoded = false;
    uint32_t ground = 0;  // other levels
    std::vector<Moving> moving;
    bool materials = true;
  };
  Mesh solid = {.key = 200};
  Mesh blended = {.key = 201, .blend = true};
  // What moves in the frame `turn`, each a metre on, with rays onto MOVING_RAYS of its triangles.
  constexpr size_t MOVING_RAYS = 40;
  const auto moving_step = [&](uint32_t turn, std::initializer_list<uint32_t> order, std::vector<Draw> draws) {
    Step step = {.draws = std::move(draws)};
    for (const uint32_t which : order) {
      constexpr std::array<std::array<uint32_t, 2>, 3> SHAPES = {{{3, 200}, {60, 2}, {2, 130}}};  // instances, the triangles of each
      Moving& thing = step.moving.emplace_back(Rowed(210 + which, SHAPES[which][0], SHAPES[which][1], 2000.f, 40.f * static_cast<float>(which * which * 5)));
      thing.draw = Draw{.mesh = (which == 2 ? &blended : &solid), .textures = 10 + (which * 7) + turn, .constants = (which * 11) + turn};
      thing.told = turn % 2 != 0;
      for (auto& place : thing.places) place[0] += static_cast<float>(turn);
      for (size_t ray = 0; ray < MOVING_RAYS; ++ray) {
        const auto& corner = thing.places[ray * (thing.places.size() / 3) / MOVING_RAYS * 3];
        step.rays.push_back({.origin = {corner[0] + (4.f / 3.f), 6.f, corner[2] + (2.f / 3.f)}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}});
      }
    }
    return step;
  };
  const auto ground_and = [&](const std::vector<helper::HitReadRay>& more) {
    std::vector<helper::HitReadRay> rays = cast.rays;
    rays.insert(rays.end(), more.begin(), more.end());
    return rays;
  };
  const std::vector<Step> steps =
      whole ? std::vector<Step>{{.draws = {house_at(400.f, 40), {.mesh = &new_barn, .textures = 50, .constants = 51, .copies = copies(600.f, 50)}}, .rays = leaf_rays, .ground = 11},
                                {.draws = {{.mesh = &leaf_mesh, .copies = {leaf->copy}}, house_at(300.f, 60)}, .rays = ground_and(leaf_rays), .decoded = true, .ground = 12},
                                {.draws = {{.mesh = &rock_mesh, .copies = {rock->copy}}}, .rays = rock_rays, .ground = 13},
                                {.rays = ground_and(leaf_rays), .decoded = true, .ground = 14},
                                {.draws = {{.mesh = &rock_mesh, .copies = {rock->copy}}}, .rays = ground_and(rock_rays), .decoded = true},
                                {.draws = {house_at(400.f, 70), shed_draw}, .rays = leaf_rays, .ground = 16}}
      : moves ? std::vector<Step>{moving_step(0, {0, 1, 2}, {house_at(300.f, 90)}),
                                  moving_step(1, {2, 0, 1}, {}),
                                  {.materials = false},
                                  moving_step(3, {1, 2, 0}, {barn_at(500.f, 91)}),
                                  moving_step(4, {0, 2}, {shed_draw}),
                                  moving_step(5, {2, 1, 0}, {house_at(400.f, 92)})}
            : std::vector<Step>{{}, {.draws = {house_at(300.f, 90), barn_at(500.f, 91)}, .ground = 21}, {.draws = {house_at(400.f, 92)}, .ground = 22}, {.draws = {barn_at(500.f, 93), house_at(300.f, 94)}}};
  constexpr size_t NEW_LEVELS = 4;      // whole's step that gets new textures
  constexpr size_t RESTARTS_AT = 2;
  constexpr size_t ADDED_AT = 4;        // moving's step that draws the shed
  std::array<wchar_t, MAX_PATH> own = {};
  GetModuleFileNameW(nullptr, own.data(), static_cast<DWORD>(own.size()));
  const uint32_t first = scene->frame;
  std::ofstream(std::filesystem::path(own.data()).parent_path() / "renodx_record_now") << first << " " << steps.size();
  std::vector<TakeAsk> asks;
  for (size_t index = 0; index < steps.size(); ++index) {
    const Step& step = steps[index];
    if (whole && index == NEW_LEVELS) ground.MakeSums(2);
    if (step.ground != 0) draw_ground(step.ground);
    if (kind == "restart" && index == RESTARTS_AT) scene->values_shift = 1;
    scene->moving = step.moving;
    scene->sends_materials = step.materials;
    asks.push_back(trace(step.draws, step.rays, step.decoded));
  }
  scene->moving.clear();
  // The recorder ends at the first trace after them.
  for (uint32_t frame = 0; frame < 3; ++frame) trace({}, {}, false);
  const std::filesystem::path take = folder / std::format("frame_{}", first);
  std::string log;
  for (const ULONGLONG until = GetTickCount64() + 60000; log.find("requests of frames") == std::string::npos; Sleep(50)) {
    if (GetTickCount64() > until) End("the recorder did not end:\n" + log);
    log = TextOf(folder / "recorder.log");
  }
  std::printf("%s", log.c_str());
  std::ofstream file(take / TAKE_ASKS, std::ios::binary);
  for (const TakeAsk& ask : asks) {
    const std::array<uint32_t, 4> head = {ask.frame, ask.decoded, ask.ring_first, static_cast<uint32_t>(ask.rays.size())};
    file.write(reinterpret_cast<const char*>(head.data()), sizeof(head));
    file.write(reinterpret_cast<const char*>(ask.rays.data()), static_cast<std::streamsize>(std::as_bytes(std::span(ask.rays)).size()));
    file.write(reinterpret_cast<const char*>(ask.answers.data()), static_cast<std::streamsize>(ask.answers.size()));
  }
  // What the frames must show for the take to be a test at all.
  bool passed = true;
  const auto say = [&](bool good, const std::string& what) {
    std::printf("  %s: %s\n", good ? "ok" : "BAD", what.c_str());
    passed = passed && good;
  };
  size_t surfaces = 0;
  size_t blends = 0;
  for (const TakeAsk& ask : asks) {
    if (ask.decoded != 0) continue;
    std::vector<helper::HitReadAnswer> answers(ask.rays.size());
    std::memcpy(answers.data(), ask.answers.data(), ask.answers.size());
    surfaces += std::ranges::count_if(answers, [](const auto& answer) { return answer.entry_surface != 0; });
    blends += std::ranges::count_if(answers, [](const auto& answer) { return answer.blend != 0; });
  }
  say(surfaces >= 20 && blends >= 4, std::format("{} hits read a surface, {} of them a blend of textures", surfaces, blends));
  if (moves) {
    size_t standing = 0;  // the frame before's: what stands
    for (size_t index = 0; index < asks.size(); ++index) {
      std::vector<helper::HitReadAnswer> answers(asks[index].rays.size());
      std::memcpy(answers.data(), asks[index].answers.data(), asks[index].answers.size());
      const size_t read = std::ranges::count_if(answers, [](const auto& answer) { return answer.entry_surface != 0; });
      const size_t moving = std::ranges::count_if(answers, [](const auto& answer) { return answer.entry_surface != 0 && answer.instance_corners != 0; });
      const bool has_shed = (index == ADDED_AT);
      // A frame without materials: the entries of what stands stay as they were, these rays read them, no light ray asks (rt_d3d12.hpp HitsReadMaterials).
      const size_t others = read - moving;
      say(moving == steps[index].rays.size() && (steps[index].materials ? others != 0 : others == standing) && (!has_shed || answers.back().entry_surface != 0),
          std::format("frame {}: {} of {} rays onto what moves read its materials, {} others theirs{}", index, moving, steps[index].rays.size(), others, has_shed ? ", the shed among them" : ""));
      standing = others;
    }
  }
  if (whole) {
    const auto fades = [&](size_t index) {
      const auto answers = decoded_of(asks[index]);
      return std::ranges::count_if(std::span(answers).last(leaf_rays.size()), [](const auto& answer) { return answer.met_numbers != 0 && answer.met_numbers != helper::HIT_READ_NUMBERS; });
    };
    say(fades(1) != 0 && fades(3) != 0, std::format("the leaf is half gone at {} rays while it is drawn, at {} while it is kept", fades(1), fades(3)));
    for (const size_t index : {1, 3, 4}) {
      const auto answers = decoded_of(asks[index]);
      const auto there = std::ranges::count_if(std::span(answers).first(cast.places.size()), [](const auto& answer) { return (answer.state & helper::HIT_READ_THERE) != 0; });
      say(static_cast<size_t>(there) == cast.places.size(), std::format("frame {}: {} of {} rays read the ground", index, there, cast.places.size()));
    }
    const size_t same = std::ranges::mismatch(asks[1].answers, asks[3].answers).in1 - asks[1].answers.begin();
    say(same < sizeof(helper::HitReadDecoded), "the ground reads otherwise once its levels are drawn anew");
  }
  const bool complete = std::filesystem::exists(take / "complete.txt");
  if (kind == "restart") {
    say(!complete && log.find("INCOMPLETE") != std::string::npos && log.find("its hits' materials are number") != std::string::npos, "another number inside the take: incomplete, and said");
  } else if (no_memory) {
    say(!complete && log.find("INCOMPLETE") != std::string::npos && log.find("no memory for their pools") != std::string::npos, "no memory in the take's last trace: incomplete, and said");
  } else {
    say(complete && log.find("INCOMPLETE") == std::string::npos, "the take is complete");
  }
  std::printf("TAKE %s\ntake_record %s: %s\n", take.string().c_str(), std::string(kind).c_str(), passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// A helper with `arguments`, its RENODX_TW_* this process'.
HANDLE StartHelper(const std::filesystem::path& exe, const std::wstring& arguments) {
  std::wstring line = std::format(L"\"{}\" 0 {}", exe.wstring(), arguments);
  STARTUPINFOW startup = {.cb = sizeof(startup)};
  PROCESS_INFORMATION process = {};
  if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &startup, &process)) End("the player does not start", HRESULT_FROM_WIN32(GetLastError()));
  CloseHandle(process.hThread);
  return process.hProcess;
}
helper::HitReadBlock* MakeAsks() {
  const std::wstring name = std::format(L"Local\\tw_placed_takes_{}", GetCurrentProcessId());
  const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(helper::HitReadBlock), name.c_str());
  auto* const block = static_cast<helper::HitReadBlock*>(mapping != nullptr ? MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr);
  if (block == nullptr) End("the rays' mapping");
  SetEnvironmentVariableW(L"RENODX_TW_TEST_HIT_READ", name.c_str());
  return block;
}
void AskAt(helper::HitReadBlock* block, const TakeAsk& ask, uint32_t frame) {
  std::ranges::copy(ask.rays, block->rays.begin());
  block->ray_count = static_cast<uint32_t>(ask.rays.size());
  block->decoded = ask.decoded;
  std::atomic_ref(block->answered_frame).store(0u);
  std::atomic_ref(block->asked_frame).store(frame, std::memory_order_release);
}
// The answers with their UNNAMED words 0: a hit's place in the top level (the processor's instances go by a hash map's order) and its colour
// map's place in the descriptor heap. Of what moves also its record, which goes by the frame's slot; its surface counts from the frame's first in the
// ring (`ring_first`). No other word may name something of the process.
std::vector<uint8_t> Named(std::vector<uint8_t> answers, bool decoded, uint32_t ring_first) {
  constexpr std::array<size_t, 2> UNNAMED = {offsetof(helper::HitReadAnswer, hit) + 4, offsetof(helper::HitReadAnswer, texture)};
  for (size_t at = 0; !decoded && at < answers.size(); at += sizeof(helper::HitReadAnswer)) {
    for (const size_t word : UNNAMED) std::memset(answers.data() + at + word, 0, sizeof(uint32_t));
    helper::HitReadAnswer answer;
    std::memcpy(&answer, answers.data() + at, sizeof(answer));
    if (answer.instance_corners == 0) continue;
    answer.hit[2] = 0;
    answer.entry_surface -= ring_first;
    std::memcpy(answers.data() + at, &answer, sizeof(answer));
  }
  return answers;
}
// How many of the rays read otherwise; the first ones' first word is printed.
size_t CountOther(const TakeAsk& ask, const std::vector<uint8_t>& got_bytes, uint32_t ring_first) {
  const std::vector<uint8_t> want = Named(ask.answers, ask.decoded != 0, ask.ring_first);
  const std::vector<uint8_t> got = Named(got_bytes, ask.decoded != 0, ring_first);
  const size_t stride = want.size() / ask.rays.size();
  size_t other = 0;
  for (size_t ray = 0; ray < ask.rays.size(); ++ray) {
    const auto differ = std::ranges::mismatch(std::span(want).subspan(ray * stride, stride), std::span(got).subspan(ray * stride, stride));
    const size_t at = differ.in1 - (std::span(want).subspan(ray * stride, stride)).begin();
    if (at == stride) continue;
    if (++other > 4) continue;
    std::array<uint32_t, 2> words = {};
    std::memcpy(&words[0], want.data() + (ray * stride) + (at / 4 * 4), 4);
    std::memcpy(&words[1], got.data() + (ray * stride) + (at / 4 * 4), 4);
    std::printf("  ray %zu, byte %zu: 0x%08X, recorded 0x%08X\n", ray, at / 4 * 4, words[1], words[0]);
  }
  return other;
}

int PlayTake(const std::filesystem::path& take, const std::filesystem::path& exe, std::optional<size_t> only) {
  constexpr DWORD MOST_MS = 180000;
  const std::vector<TakeAsk> asks = ReadAsks(take);
  std::array<wchar_t, 16> offset_text = {};
  GetEnvironmentVariableW(L"RENODX_TW_PLAY_FRAME_OFFSET", offset_text.data(), static_cast<DWORD>(offset_text.size()));
  const uint32_t offset = std::wcstoul(offset_text.data(), nullptr, 10);
  helper::HitReadBlock* const block = MakeAsks();
  size_t other = 0;
  for (size_t index = 0; index < asks.size(); ++index) {
    const TakeAsk& ask = asks[index];
    if (only && *only != index) continue;
    AskAt(block, ask, ask.frame + offset);
    const std::filesystem::path dump = exe.parent_path() / std::format("take_play_{}_{}", GetCurrentProcessId(), index);
    const HANDLE process = StartHelper(exe, std::format(L"play \"{}\" \"{}\"", take.wstring(), dump.wstring()));
    DWORD code = STILL_ACTIVE;
    if (WaitForSingleObject(process, MOST_MS) != WAIT_OBJECT_0) {
      TerminateProcess(process, 9);  // this test's own
      End(std::format("frame {}'s play did not end in {} s", index, MOST_MS / 1000));
    }
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    const std::string log = TextOf(dump / "renodx-tw-play.log");
    if (code != 0 || block->answered_frame != ask.frame + offset) {
      std::printf("%s", log.c_str());
      End(std::format("frame {}'s play ended in {}, its rays were {}answered", index, code, block->answered_frame == ask.frame + offset ? "" : "not "));
    }
    if (index == 0 || only) std::printf("%s", log.c_str());
    std::vector<uint8_t> got(ask.answers.size());
    std::memcpy(got.data(), block->answers.data(), got.size());
    const size_t differ = CountOther(ask, got, block->ring_first);
    std::printf("frame %zu: %zu of %zu rays read otherwise than recorded\n", index, differ, ask.rays.size());
    std::fflush(stdout);
    other += differ;
    std::error_code ignored;
    std::filesystem::remove_all(dump, ignored);  // this play's own
  }
  std::printf("take_play: %s\n", other == 0 ? "PASS" : "FAIL");
  return other == 0 ? 0 : 1;
}

int ResidentTake(const std::filesystem::path& take, const std::filesystem::path& exe, const std::filesystem::path& control) {
  constexpr ULONGLONG MOST_MS = 180000;
  const std::vector<TakeAsk> asks = ReadAsks(take);
  helper::HitReadBlock* const block = MakeAsks();
  std::filesystem::create_directories(control);
  const HANDLE process = StartHelper(exe, std::format(L"serve \"{}\" \"{}\"", take.wstring(), control.wstring()));
  // The snapshot is of some loops' end: the frames after it are numbered that many loops later.
  constexpr std::string_view SNAPSHOT = "Snapshot after ";
  std::string log;
  for (const ULONGLONG until = GetTickCount64() + MOST_MS; log.find(SNAPSHOT) == std::string::npos; log = TextOf(control / "resident.log")) {
    if (GetTickCount64() < until && WaitForSingleObject(process, 50) == WAIT_TIMEOUT) continue;
    TerminateProcess(process, 9);  // this test's own
    End("the resident did not load:\n" + TextOf(control / "resident.log"));
  }
  const uint32_t loops = std::strtoul(log.c_str() + log.find(SNAPSHOT) + SNAPSHOT.size(), nullptr, 10);
  const uint32_t frame = asks.front().frame + (loops * static_cast<uint32_t>(asks.size()));
  const auto command = [&](uint32_t number, const std::string& name, const std::string& arguments) {
    // Whole at once: written beside it, then renamed.
    std::ofstream(control / "next.json") << std::format(R"({{"protocol":"renodx-resident v1","n":{},"cmd":"{}","args":{}}})", number, name, arguments);
    std::filesystem::rename(control / "next.json", control / std::format("cmd_{}.json", number));
    const std::filesystem::path answer = control / std::format("ans_{}.json", number);
    for (const ULONGLONG until = GetTickCount64() + MOST_MS; !std::filesystem::exists(answer); Sleep(20)) {
      if (GetTickCount64() < until && WaitForSingleObject(process, 0) == WAIT_TIMEOUT) continue;
      std::printf("%s", TextOf(control / "resident.log").c_str());
      TerminateProcess(process, 9);
      End(std::format("no answer to the resident's command {}", number));
    }
    const std::string text = TextOf(answer);
    std::printf("  %s: %s\n", name.c_str(), text.substr(0, 600).c_str());
    return text;
  };
  TakeAsk after_first = asks.front();
  std::array<std::vector<uint8_t>, 2> got;
  std::array<uint32_t, 2> ring_first = {};
  bool reset = true;
  for (uint32_t dump = 0; dump < got.size(); ++dump) {
    AskAt(block, asks.front(), frame);
    const std::string answer = command(dump + 1, "dump", std::format(R"({{"folder":"dump_{}","frames":2}})", dump));
    reset = reset && answer.find(R"("status":"OK")") != std::string::npos && answer.find("full_reload") == std::string::npos;
    if (block->answered_frame != frame) End(std::format("the resident's dump {} did not answer frame {}", dump, frame));
    got[dump].resize(after_first.answers.size());
    std::memcpy(got[dump].data(), block->answers.data(), got[dump].size());
    ring_first[dump] = block->ring_first;
  }
  command(3, "stop", "{}");
  WaitForSingleObject(process, 30000);
  after_first.answers = got[0];
  after_first.ring_first = ring_first[0];
  const size_t other = CountOther(after_first, got[1], ring_first[1]);
  std::printf("%s", TextOf(control / "resident.log").c_str());
  std::printf("  %zu of %zu rays read otherwise after the second reset; %s\ntake_resident: %s\n", other, asks.front().rays.size(), reset ? "two resets" : "a reset failed or was a full reload",
              (reset && other == 0) ? "PASS" : "FAIL");
  return (reset && other == 0) ? 0 : 1;
}

int TakeMain(std::span<char*> arguments) {
  const std::string_view stage = arguments[2];
  const std::filesystem::path given = std::filesystem::absolute(arguments.size() > (stage == "take_record" ? 4u : 3u) ? arguments[stage == "take_record" ? 4 : 3] : "");
  if (stage == "take_play" && arguments.size() > 4) return PlayTake(given, arguments[4], arguments.size() > 5 ? std::optional<size_t>(std::strtoul(arguments[5], nullptr, 10)) : std::nullopt);
  if (stage == "take_resident" && arguments.size() > 5) return ResidentTake(given, arguments[4], std::filesystem::absolute(arguments[5]));
  constexpr std::array<std::string_view, 5> KINDS = {"whole", "still", "restart", "no_memory", "moving"};
  if (stage != "take_record" || arguments.size() < 5 || std::ranges::find(KINDS, arguments[3]) == KINDS.end()) End("placed_materials.exe <cso folder> take_record <whole | still | restart | no_memory | moving> <folder> | take_play <take> <helper> [frame] | take_resident <take> <helper> <control folder>");
  SetEnvironmentVariableW(L"RENODX_TW_RECORD", given.c_str());
  if (std::string_view(arguments[3]) == "no_memory") {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_MATERIAL_POOLS", std::to_wstring(NO_MEMORY_FROM).c_str());
  }
  static Scene scene;
  scene.sea_tile = Ground::SEA_TILE;
  scene.steep_tile = Ground::STEEP_TILE;
  scene.shows_leaf = true;
  scene.Open(arguments[1]);
  scene.WaitForTraces();
  const int code = RecordTake(&scene, arguments[1], arguments[3], given);
  bridge_api::Shutdown();
  return code;
}
