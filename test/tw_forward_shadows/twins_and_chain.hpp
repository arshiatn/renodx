// Two proofs over every row (R-2041 step 6b), after tests.cpp's own functions (it includes this file once, before main). What
// they hold is NVIDIA's whole light (one visibility on the whole of the sun's light sample: RTXPT PathTracerNEE.hlsli, Remix
// integrator_direct.slangh) and, in the test arm, the game's strengths (forward_shadows.hpp's READ_RULES).
// - Twins (scope `twins`): the 256 builds with the game's shadows off against their shadowed siblings (fold_table.tsv's
//   `reference`), both on frames made by name (Frame::by_name), the siblings on a lit atlas:
//   the pair check (both as the game has them: at most 1e-4 apart; a pair over it is named, out of the two bars and fails
//   the run; must fail: the frames by instruction count and binding order in the names' place, over 200 pairs out),
//   W6b in NVIDIA's form (both with the whole light, v 0 / 0.25 / 0.3 / 0.5 / 0.75 / 1: <= 1e-4; must fail, > 1e-3: the twin
//   unpatched, v 0) and in the game's (the twin by its rule, the sibling at its shadow's end: the same; must fail, > 1e-3: the
//   80 skins' squared reads once, v 0.5; the campaign sea's floor 0, v 0; the 50 fog reads shadowed too, v 0; one that does not fire fails).
//   An OIT twin by its node words: equal, and a must-fail counts when one differs. Counted by loaded set.
// - The chain (scope `chain`): the 2039 sun-lit rows through the add-on's patches in its order (addon.cpp): 1. view_share's
//   (with the add-on's region reads), 2. ours in the form forward_shadows::Install gives the row with every row bound (the
//   battle's plane and river at the shadow's end, and once more on the whole light), 3. the caustics, 4. Grass Height
//   Distance's fade (grass_fade.hpp, its ten sun-lit rows), 5. the in-draw motion's targets, made from what the others left,
//   where the shader takes them.
//   On the processor, every row: none empty, the 10 waters take the caustics with our patch and without, a shader takes the
//   motion's targets with our patch exactly when it does without, and on the whole light each read of the sun's colour gets the
//   factor it gets when our patch is alone.
//   On the card: made (every last shader taken); nothing bound (the last shader = view_share's output, 0 values differ on three
//   frames, a reader on the three atlases; must fail: t49 at v 0, on every row); still moves (v 0.5: the picture of our patch
//   alone on the game's bytes <= 1e-6; must fail: the motion version made from the game's bytes in the patched ones' place, v 0
//   moves nothing).
#pragma once

namespace {

// A row's frame, `name_seeded` by name, the vertex shader with the motion's outputs from `motion_register` on (0: without).
bool RowFrame(const std::vector<uint8_t>& code, uint32_t hash, FrameKind kind, bool name_seeded, UINT motion_register, Frame* frame) {
  frame->by_name = name_seeded;
  frame->motion_register = motion_register;
  const auto row = std::ranges::lower_bound(twattila::forward_census::FORWARD_ROWS, hash, {}, &twattila::forward_census::ForwardRow::hash);
  frame->replicate_atlas = std::string_view(row->builds).find("fetch4/") != std::string_view::npos;
  return MakeFrame(code, kind, frame);
}

int Twins(const std::map<uint32_t, std::filesystem::path>& files, const std::filesystem::path& fold_table, const std::set<uint32_t>& only) {
  using twattila::forward_census::ForwardKind;
  constexpr double SAME = 1e-4;
  constexpr double SEEN = 1e-3;
  constexpr std::array<float, 6> VISIBILITIES = {0.f, 0.25f, 0.3f, 0.5f, 0.75f, 1.f};
  constexpr size_t HALF_VISIBLE = 3;
  constexpr std::array<uint32_t, LOADED_SETS> TWIN_ROWS = {204, 204, 256};
  constexpr uint32_t WRONG_FRAMES_OUT = 200;  // the pair check's must-fail: more than so many
  enum MustFail : uint8_t { UNPATCHED, NOT_SQUARED, NO_FLOOR, FOG_SHADOWED, MUST_FAILS };
  constexpr std::array<const char*, MUST_FAILS> NAMES = {"NVIDIA's form: the twin unpatched, v 0", "the game's form: the squared reads once, v 0.5",
                                                         "the game's form: no floor, v 0", "the game's form: the fog's read shadowed too, v 0"};
  constexpr std::array<uint32_t, MUST_FAILS> WANTED = {256, 80, 1, 50};
  // The table's siblings: its `reference` column.
  std::map<uint32_t, uint32_t> siblings;
  {
    std::ifstream in(fold_table);
    size_t column = SIZE_MAX;
    for (std::string line; std::getline(in, line);) {
      std::vector<std::string> fields;
      for (const auto part : std::views::split(line, '\t')) fields.emplace_back(part.begin(), part.end());
      if (column == SIZE_MAX) {
        column = static_cast<size_t>(std::ranges::find(fields, "reference") - fields.begin());
      } else if (column < fields.size()) {
        siblings[static_cast<uint32_t>(std::stoul(fields[0], nullptr, 16))] = static_cast<uint32_t>(std::stoul(fields[column], nullptr, 16));
      }
    }
  }
  struct Counts {
    uint32_t rows = 0;
    uint32_t out = 0;     // over the pair check
    uint32_t failed = 0;  // of the rest, over a bar
    std::array<uint32_t, MUST_FAILS> asked = {};
    std::array<uint32_t, MUST_FAILS> fires = {};
  };
  std::array<Counts, LOADED_SETS> counts = {};
  std::array<double, 3> largest = {};  // the pair check's, W6b's in NVIDIA's form, in the game's
  std::array<std::string, MUST_FAILS> misses;
  uint32_t wrong_frames_out = 0, extra_frames = 0;
  int failures = 0;
  for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
    if (row.kind != ForwardKind::TWIN || (!only.empty() && !only.contains(row.hash))) continue;
    const uint32_t sibling_hash = siblings.contains(row.hash) ? siblings.at(row.hash) : 0;
    const auto code = files.contains(row.hash) ? ReadBytes(files.at(row.hash)) : std::vector<uint8_t>();
    const auto sibling_code = files.contains(sibling_hash) ? ReadBytes(files.at(sibling_hash)) : std::vector<uint8_t>();
    const auto game_reads = Rule(row.hash, true);
    const auto patched = [&code](std::span<const SunRead> reads) { return ambient_patch::Patch(code, true, 1, true, true, true, 0, reads); };
    const auto game_patch = patched(game_reads);
    // The fog's reads: those the patch leaves in the game's tokens.
    const auto game_sites = ReadSites(code, game_patch, 0.f);
    const auto fog_reads = std::ranges::count_if(game_sites, &ReadSite::constant);
    const auto twin = Shader(code), sibling = Shader(sibling_code);
    const std::array twin_forms = {Shader(patched(Rule(row.hash, false))), Shader(game_patch)};
    const std::array sibling_forms = {Shader(ambient_patch::Patch(sibling_code, true, 1, true, true, true, 0, Rule(sibling_hash, false))),
                                      Shader(ambient_patch::Patch(sibling_code, true, 1, true, true))};
    // The must-fails' twins: the rule with one strength wrong.
    std::array<ComPtr<ID3D11PixelShader>, MUST_FAILS> wrong = {twin};
    std::array<bool, MUST_FAILS> asked = {true};
    std::vector<SunRead> reads(game_reads.begin(), game_reads.end());
    for (auto& read : reads) read.first = std::min<uint8_t>(read.first, 1);
    if (std::ranges::any_of(game_reads, [](const SunRead& read) { return read.first == 2; })) {
      asked[NOT_SQUARED] = true;
      wrong[NOT_SQUARED] = Shader(patched(reads));
    }
    reads.assign(game_reads.begin(), game_reads.end());
    for (auto& read : reads) read.second = 0.f;
    if (std::ranges::any_of(game_reads, [](const SunRead& read) { return read.second != 0.f; })) {
      asked[NO_FLOOR] = true;
      wrong[NO_FLOOR] = Shader(patched(reads));
    }
    bool fog_shadowed = true;
    if (fog_reads != 0) {
      reads.assign(game_reads.begin(), game_reads.end());
      for (size_t index = 0; index < reads.size() && index < game_sites.size(); ++index) {
        if (game_sites[index].constant) reads[index] = {uint8_t{1}, 0.f};
      }
      const auto every_read = EveryReadPatch(code, true, reads);
      const auto sites = ReadSites(code, every_read, 0.f);
      fog_shadowed = sites.size() == game_sites.size() && std::ranges::none_of(sites, &ReadSite::constant);
      asked[FOG_SHADOWED] = true;
      wrong[FOG_SHADOWED] = Shader(every_read);
    }
    std::string text;
    bool made = twin && sibling && fog_shadowed && !game_sites.empty() && std::ranges::none_of(twin_forms, [](const auto& shader) { return !shader; })
                && std::ranges::none_of(sibling_forms, [](const auto& shader) { return !shader; });
    for (size_t index = 0; index < MUST_FAILS; ++index) made = made && (wrong[index] || !asked[index]);
    double pair_apart = 0.0, wrong_frames_apart = 0.0;
    std::array<double, 2> form_apart = {};
    std::array<double, MUST_FAILS> seen = {};
    std::vector<FrameKind> kinds(FRAME_KINDS.begin(), FRAME_KINDS.end());
    for (size_t frame_index = 0; made && frame_index < kinds.size(); ++frame_index) {
      const FrameKind kind = kinds[frame_index];
      const char* tag = FRAME_NAMES[static_cast<size_t>(kind)];
      const bool captured = kind == FrameKind::CAPTURED || kind == FrameKind::CAPTURED_GLINT;
      const auto size = [captured](const Apart& apart) { return captured ? apart.relative : apart.largest; };
      Frame twin_frame, sibling_frame;
      if (!RowFrame(code, row.hash, kind, true, 0, &twin_frame) || !RowFrame(sibling_code, sibling_hash, kind, true, 0, &sibling_frame)) {
        made = false;
        break;
      }
      // The pair check, and on the frames by instruction count and binding order until one tells the two apart.
      const double pair = size(Compare(Run(twin_frame, twin.Get(), Atlas::LIT, -1.f, true), Run(sibling_frame, sibling.Get(), Atlas::LIT, -1.f, true)));
      pair_apart = std::max(pair_apart, pair);
      if (pair > SAME) text += std::format("pair check {}: {:.3g}; ", tag, pair);
      if (wrong_frames_apart <= SAME && frame_index < FRAME_KINDS.size()) {
        Frame twin_other, sibling_other;
        if (RowFrame(code, row.hash, kind, false, 0, &twin_other) && RowFrame(sibling_code, sibling_hash, kind, false, 0, &sibling_other)) {
          wrong_frames_apart = std::max(wrong_frames_apart, size(Compare(Run(twin_other, twin.Get(), Atlas::LIT, -1.f, true), Run(sibling_other, sibling.Get(), Atlas::LIT, -1.f, true))));
        }
      }
      // W6b: the two forms at each visibility.
      std::array<std::array<Values, VISIBILITIES.size()>, 2> sibling_out;
      for (size_t form = 0; form < twin_forms.size(); ++form) {
        for (size_t index = 0; index < VISIBILITIES.size(); ++index) {
          const float occlusion = 1.f - VISIBILITIES[index];
          sibling_out[form][index] = Run(sibling_frame, sibling_forms[form].Get(), Atlas::LIT, occlusion, true);
          const double apart = size(Compare(Run(twin_frame, twin_forms[form].Get(), Atlas::LIT, occlusion, true), sibling_out[form][index]));
          form_apart[form] = std::max(form_apart[form], apart);
          if (apart > SAME) text += std::format("W6b {} v {} {}: {:.3g}; ", form == 0 ? "NVIDIA's form" : "the game's form", VISIBILITIES[index], tag, apart);
        }
      }
      bool fired = true;
      for (size_t index = 0; index < MUST_FAILS; ++index) {
        if (!asked[index]) continue;
        const size_t at = (index == NOT_SQUARED) ? HALF_VISIBLE : 0;
        const auto out = Run(twin_frame, wrong[index].Get(), Atlas::LIT, (index == UNPATCHED) ? -1.f : 1.f - VISIBILITIES[at], true);
        seen[index] = std::max(seen[index], size(Compare(out, sibling_out[(index == UNPATCHED) ? 0 : 1][at])));
        fired = fired && seen[index] > SEEN;
      }
      // The other frames for a row these left blind.
      if (!fired && frame_index + 1 == FRAME_KINDS.size()) {
        kinds.insert(kinds.end(), {FrameKind::GLINT, FrameKind::RESEED, FrameKind::CAPTURED, FrameKind::CAPTURED_GLINT});
        ++extra_frames;
      }
    }
    if (!made) text = "a shader or a frame not made, or the fog's read not found; ";
    const bool pair_out = pair_apart > SAME;
    if (!text.empty()) ++failures;
    if (!text.empty() || !only.empty()) {
      std::printf("  %08X against %08X%s: %s\n", row.hash, sibling_hash, pair_out ? " (out of W6b)" : "", text.empty() ? "pass" : (text + "FAIL").c_str());
    }
    wrong_frames_out += (wrong_frames_apart > SAME) ? 1 : 0;
    largest[0] = std::max(largest[0], pair_apart);
    if (!pair_out) {
      largest[1] = std::max(largest[1], form_apart[0]);
      largest[2] = std::max(largest[2], form_apart[1]);
    }
    const std::array<bool, LOADED_SETS> in_set = {row.set == twattila::forward_census::ForwardSet::VANILLA, row.loads_with_tdd, true};
    for (size_t set = 0; set < LOADED_SETS; ++set) {
      if (!in_set[set]) continue;
      ++counts[set].rows;
      counts[set].out += pair_out ? 1 : 0;
      counts[set].failed += (!pair_out && !text.empty()) ? 1 : 0;
      for (size_t index = 0; index < MUST_FAILS; ++index) {
        counts[set].asked[index] += asked[index] ? 1 : 0;
        counts[set].fires[index] += (seen[index] > SEEN) ? 1 : 0;
      }
    }
    for (size_t index = 0; index < MUST_FAILS; ++index) {
      if (!asked[index] || seen[index] > SEEN) continue;
      misses[index] += std::format(" {:08X} ({:.2g})", row.hash, seen[index]);
      ++failures;
    }
  }
  for (size_t set = 0; set < LOADED_SETS; ++set) {
    const auto& count = counts[set];
    const bool short_of = only.empty() && count.rows != TWIN_ROWS[set];
    std::printf("Twins, %s: %u rows (want %u), %u out by the pair check, %u of the rest over a bar%s\n", SET_NAMES[set], count.rows, TWIN_ROWS[set], count.out, count.failed,
                short_of ? ": FAIL" : "");
    failures += short_of ? 1 : 0;
    for (size_t index = 0; index < MUST_FAILS; ++index) std::printf("  must-fail (%s): over 1e-3 on %u of %u rows\n", NAMES[index], count.fires[index], count.asked[index]);
  }
  const auto& all = counts[UNION_SET];
  std::printf("Twins: the pair check at most %.3g apart, W6b %.3g in NVIDIA's form and %.3g in the game's; %u rows on more than three frames\n", largest[0], largest[1], largest[2], extra_frames);
  for (size_t index = 0; index < MUST_FAILS; ++index) {
    const bool count_differs = only.empty() && all.asked[index] != WANTED[index];
    if (misses[index].empty() && !count_differs) continue;
    std::printf("  must-fail (%s): want %u rows%s%s: FAIL\n", NAMES[index], WANTED[index], misses[index].empty() ? "" : ", not on", misses[index].c_str());
    failures += count_differs ? 1 : 0;
  }
  const bool blind = only.empty() ? wrong_frames_out <= WRONG_FRAMES_OUT : wrong_frames_out == 0;
  std::printf("  pair check must-fail (the frames by instruction count and binding order): %u of %u pairs out (want over %u)%s\n", wrong_frames_out, all.rows, WRONG_FRAMES_OUT, blind ? ": FAIL" : "");
  failures += blind ? 1 : 0;
  std::printf("Twins: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}

// `part` of `parts`: the rows drawn on the card (the processor's checks run on every row each time).
int Chain(const std::map<uint32_t, std::filesystem::path>& files, const std::set<uint32_t>& only, uint32_t part, uint32_t parts) {
  using twattila::forward_census::ForwardFamily;
  using twattila::forward_census::ForwardKind;
  constexpr uint32_t MOTION_REGISTER = 10;
  constexpr uint32_t CAUSTIC_ROWS = 10;
  constexpr uint32_t GRASS_ROWS = 10;  // sun-lit ones of the fade's 13 shaders
  constexpr float V = 0.25f;  // tells every strength of a rule from the others
  // The chain as the add-on makes it, `with_ours` or without our patch.
  struct Patched {
    std::vector<uint8_t> share;   // after view_share: the game's bytes where it has nothing to do
    std::vector<uint8_t> shadow;  // after ours
    std::vector<uint8_t> water;   // after the caustics
    std::vector<uint8_t> grass;   // after the grass fade
    std::vector<uint8_t> last;
    bool motion = false;
  };
  const std::vector<std::string> whole_textures(view_share_patch::WHOLE_TEXTURES.begin(), view_share_patch::WHOLE_TEXTURES.end());
  const auto ours_of = [](const std::vector<uint8_t>& code, uint32_t hash, bool whole_light) {
    return ambient_patch::Patch(code, true, 1, true, true, whole_light, 0, whole_light ? Rule(hash, false) : std::span<const SunRead>());
  };
  const auto chain_of = [&](const std::vector<uint8_t>& code, uint32_t hash, bool whole_light, bool with_ours) {
    Patched patched;
    const auto region = std::ranges::find(view_share_patch::REGION_SLOTS, hash, &std::pair<uint32_t, uint64_t>::first);
    patched.share = view_share_patch::Patch(code, view_share_patch::Reflect(code, twattila::dxbc::Read(code), whole_textures),
                                            region != view_share_patch::REGION_SLOTS.end() ? region->second : 0).code;
    if (patched.share.empty()) patched.share = code;
    patched.shadow = with_ours ? ours_of(patched.share, hash, whole_light) : patched.share;
    const auto water = std::ranges::find(water_patch::WATER_SHADERS, hash, &water_patch::WaterShader::hash);
    patched.water = (water != water_patch::WATER_SHADERS.end() && water->caustics) ? water_patch::PatchWaterCaustics(patched.shadow, *water) : patched.shadow;
    patched.grass = std::ranges::find(grass_patch::HASHES, hash) != grass_patch::HASHES.end() ? grass_patch::Patch(patched.water, false) : patched.water;
    patched.last = twattila::dxbc::AddMotionTargets(patched.grass, MOTION_REGISTER);
    patched.motion = !patched.last.empty();
    if (!patched.motion) patched.last = patched.grass;
    return patched;
  };
  uint32_t rows = 0, chains = 0, share_rows = 0, region_rows = 0, caustic_rows = 0, grass_rows = 0, motion_rows = 0, whole_rows = 0;
  uint32_t drawn = 0, reader_rows = 0, moved = 0, drawn_motion = 0, game_motion_still = 0;
  double largest = 0.0;
  int failures = 0;
  std::string blind;  // rows v 0 moves nothing on
  for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
    if (row.kind == ForwardKind::NOT_SUN_LIT || (!only.empty() && !only.contains(row.hash))) continue;
    const auto code = files.contains(row.hash) ? ReadBytes(files.at(row.hash)) : std::vector<uint8_t>();
    const bool reader = row.kind == ForwardKind::READER;
    const bool on_card = rows++ % parts == part - 1;
    // As Install gives them out with every row bound; the battle's plane and river on the whole light too.
    std::vector<bool> forms = {!reader || row.family == ForwardFamily::WATER};
    if (std::ranges::find(twattila::forward_shadows::BATTLE_WATER, row.hash) != twattila::forward_shadows::BATTLE_WATER.end()) forms = {false, true};
    for (const bool whole_light : forms) {
      ++chains;
      std::string text;
      const auto ours = chain_of(code, row.hash, whole_light, true);
      const auto without = chain_of(code, row.hash, whole_light, false);
      const auto alone = ours_of(code, row.hash, whole_light);
      if (code.empty() || ours.shadow.empty() || ours.water.empty() || without.water.empty() || ours.grass.empty() || without.grass.empty() || alone.empty()) {
        std::printf("  %08X chain: a patch is empty (ours %zu bytes, the caustics %zu with ours, %zu without, the grass fade %zu and %zu): FAIL\n", row.hash, ours.shadow.size(), ours.water.size(), without.water.size(),
                    ours.grass.size(), without.grass.size());
        ++failures;
        continue;
      }
      share_rows += (without.share != code) ? 1 : 0;
      region_rows += (std::ranges::find(view_share_patch::REGION_SLOTS, row.hash, &std::pair<uint32_t, uint64_t>::first) != view_share_patch::REGION_SLOTS.end()) ? 1 : 0;
      caustic_rows += (ours.water != ours.shadow && without.water != without.share) ? 1 : 0;
      grass_rows += (ours.grass != ours.water && without.grass != without.water) ? 1 : 0;
      motion_rows += ours.motion ? 1 : 0;
      if (ours.motion != without.motion) text += std::format("motion targets {} our patch only; ", ours.motion ? "with" : "without");
      if (whole_light) {
        ++whole_rows;
        const auto in_chain = ReadSites(without.share, ours.shadow, V);
        const auto by_itself = ReadSites(code, alone, V);
        const bool same = !in_chain.empty() && std::ranges::equal(in_chain, by_itself, [](const ReadSite& a, const ReadSite& b) {
          return a.constant == b.constant && a.brightness == b.brightness && (a.factor == b.factor || (std::isnan(a.factor) && std::isnan(b.factor)));
        });
        if (!same) text += "a read of the sun's colour gets another factor than from our patch alone; ";
      }
      if (on_card) {
        ++drawn;
        reader_rows += reader ? 1 : 0;
        drawn_motion += ours.motion ? 1 : 0;
        const auto share = Shader(without.share), last = Shader(ours.last), step = Shader(alone);
        const auto game_motion = ours.motion ? Shader(twattila::dxbc::AddMotionTargets(code, MOTION_REGISTER)) : ComPtr<ID3D11PixelShader>();
        if (!share || !last || !step || (ours.motion && !game_motion)) {
          text += "made: a shader the card refuses; ";
        }
        bool moves = false, still = true;
        std::vector<FrameKind> kinds(FRAME_KINDS.begin(), FRAME_KINDS.end());
        for (size_t frame_index = 0; text.empty() && frame_index < kinds.size(); ++frame_index) {
          const char* tag = FRAME_NAMES[static_cast<size_t>(kinds[frame_index])];
          Frame frame;
          if (!RowFrame(code, row.hash, kinds[frame_index], false, ours.motion ? MOTION_REGISTER : 0, &frame)) {
            text += std::format("no {} frame; ", tag);
            break;
          }
          // Nothing bound; must fail: v 0.
          Values lit;
          for (const Atlas atlas : {Atlas::LIT, Atlas::SHADOWED, Atlas::HALF}) {
            if (!reader && atlas != Atlas::LIT) continue;
            const auto before = Run(frame, share.Get(), atlas, -1.f, true);
            if (const Apart apart = Compare(Run(frame, last.Get(), atlas, -1.f, true), before); apart.values != 0) {
              text += std::format("nothing bound, {} atlas {}: {} values differ, at most {:.3g}; ", tag, static_cast<int>(atlas), apart.values, apart.largest);
            }
            if (atlas == Atlas::LIT) lit = before;
          }
          moves = moves || Compare(Run(frame, last.Get(), Atlas::LIT, 1.f, true), lit).values != 0;
          // The picture of our patch alone.
          const Apart half = Compare(Run(frame, last.Get(), Atlas::LIT, 0.5f, true), Run(frame, step.Get(), Atlas::LIT, 0.5f, true));
          largest = std::max(largest, half.largest);
          if (half.largest > TOLERANCE) text += std::format("v 0.5, {}: {} values differ from our patch alone, at most {:.3g}; ", tag, half.values, half.largest);
          if (game_motion) still = still && Compare(Run(frame, game_motion.Get(), Atlas::LIT, 1.f, true), lit).values == 0;
          if (!moves && frame_index + 1 == FRAME_KINDS.size()) kinds.insert(kinds.end(), {FrameKind::GLINT, FrameKind::RESEED});
        }
        moved += moves ? 1 : 0;
        game_motion_still += (ours.motion && still) ? 1 : 0;
        if (!moves) blind += std::format(" {:08X}", row.hash);
        if (ours.motion && !still) text += "MUST-FAIL: v 0 moves the motion version made from the game's bytes; ";
      }
      if (!text.empty()) ++failures;
      if (!text.empty() || !only.empty()) {
        std::printf("  %08X chain, %s%s: %s\n", row.hash, whole_light ? "whole light" : "at the shadow's end", ours.motion ? ", motion targets" : "", text.empty() ? "pass" : (text + "FAIL").c_str());
      }
    }
  }
  const bool count_differs = only.empty() && (rows != SUN_LIT_ROWS || caustic_rows != CAUSTIC_ROWS + 2 || grass_rows != GRASS_ROWS);
  std::printf("Chain: %u rows (want %u) in %u chains (the battle's plane and river in both forms): %u patched by view_share, %u with region reads, %u on the whole light, %u with the caustics (want %u), %u with the grass fade (want %u), %u take the motion's targets%s\n",
              rows, SUN_LIT_ROWS, chains, share_rows, region_rows, whole_rows, caustic_rows, CAUSTIC_ROWS + 2, grass_rows, GRASS_ROWS, motion_rows, count_differs ? ": FAIL" : "");
  failures += count_differs ? 1 : 0;
  std::printf("Drawn (part %u of %u): %u chains, %u of readers; v 0 moves %u; at v 0.5 at most %.3g from our patch alone; the motion version made from the game's bytes stands still on %u of %u\n",
              part, parts, drawn, reader_rows, moved, largest, game_motion_still, drawn_motion);
  if (!blind.empty()) {
    std::printf("  v 0 moves nothing on%s: FAIL\n", blind.c_str());
    ++failures;
  }
  std::printf("Chain: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}

}  // namespace
