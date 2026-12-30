/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The path reuse arms' tests on the ReSTIR PT module's small picture, on the graphics card (R-2560, R-2562, R-2564, R-2565).
// tests.exe <repository> <dxc folder> <RTXDI Include folder> <part>; the pictures go to planes\, their list to planes\<part>.txt
// for reuse_judge.py. Parts: bodies (a bounce point as a triangle of its body, without a ray: bodies.hpp), truth (rt_pt_truth.hlsl's sum against the processor's), price (what a frame costs), still, edge,
// walk, horse (the views' truths and NVIDIA's shipped form on them), boost, lag, board (three readings of NVIDIA's shipped form);
// pairs (P-1 to P-3, C-1, C-3), pair_even, pair_above (P-4 where a partner counts more often), pair_still, pair_alone, pair_edge, pair_fresh, pair_walk, pair_horse (the arms with neighbours in
// pairs on the same views: their lists are read behind still, edge, walk and horse); body_* (light that bounces off moving bodies:
// body_views.hpp); fade* (paths past a thing that the game fades out: fade.hpp).

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../tw_rt_pt/check.hpp"
#include "./bodies.hpp"
#include "./body_views.hpp"
#include "./fade.hpp"
#include "./last_water.hpp"
#include "./pairs.hpp"
#include "./views.hpp"

namespace tw_rt_pt {

constexpr double PI = 3.14159265358979;

inline PictureCamera FirstCamera() { return PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12); }

// The room with nothing moving.
inline View Still() {
  return {.name = "still", .at = [](uint32_t) { return Moment{.camera = FirstCamera()}; }};
}
// The same with one material on every tile: RTXDI's rule asks for like ones, and of tiles in 16 colours and roughnesses it leaves a
// pixel 12 % of its partners, of one 25 %.
inline View StillEven() {
  View view = Still();
  view.name = "still_even";
  view.one_material = true;
  return view;
}
// The room from straight above: 36 % of the partners count.
inline View Above() {
  return {.name = "above", .at = [](uint32_t) { return Moment{.camera = PictureCameraAt({-2., 8., 2.}, 0., -PI / 2.)}; }};
}
// The box walks `step` metres a frame away to the left, one face leading and one trailing in the picture, while the camera goes
// 3 cm a frame to the right and the first lamp swings by `swing` over 20 frames. The swing alone takes NVIDIA's unbiased form out of
// bar A in most tiles (it trails by up to 11 %), as the walking body does around it: bar M asks for the light NVIDIA's form gives.
inline View Walk(const std::string& name, double step, double swing = 0.3, double camera = 0.03) {
  return {.name = name, .at = [step, swing, camera](uint32_t number) {
            const double along = step * number * std::sqrt(0.5);
            return Moment{.camera = PictureCameraAt({-2. + (camera * number), 3.1, -9.}, 0.15, -0.12),
                          .box = {static_cast<float>(-along), static_cast<float>(along)},
                          .lamps = {static_cast<float>(1. + (swing * std::sin(2. * PI * number / 20.))), 1.f, 1.f}};
          }};
}
// The box stands 40 frames, then lies 6 m aside: ground and wall that no frame has seen.
constexpr uint32_t STEP_ASIDE = 40;
inline View Uncovered() {
  return {.name = "uncovered", .at = [](uint32_t number) { return Moment{.camera = FirstCamera(), .box = {number < STEP_ASIDE ? 0.f : 6.f, 0.f}}; }};
}
// CreateSoftEdge's floor from straight above, with its slab or (`open`) without.
inline View Edge(bool open) {
  return {.name = open ? "edge_open" : "edge", .at = [open](uint32_t) { return Moment{.camera = PictureCameraAt({0., 1.3, 2.66}, 0., -PI / 2.), .box = {open ? 1000.f : 0.f, 0.f}, .lamps = {}}; }, .bounces = 0, .shade = false};
}
// CreateSoftEdge(overhead)'s: the board stands 40 frames, then walks 1.4 m/s at 60 frames a second for 60.
constexpr uint32_t BOARD_STANDS = 40;
constexpr uint32_t BOARD_END = 99;
constexpr double BOARD_STEP = 1.4 / 60.;
inline View Board(const std::string& name, double aside, bool open) {
  return {.name = name, .at = [aside, open](uint32_t number) {
            const double walked = BOARD_STEP * (static_cast<double>(std::clamp(number, BOARD_STANDS - 1, BOARD_END)) - BOARD_END);
            return Moment{.camera = PictureCameraAt({0., 3.9, 3.5}, 0., -PI / 2.), .box = {open ? 1000.f : static_cast<float>(0.9 + walked + aside), 0.f}, .lamps = {}};
          },
          .bounces = 0, .shade = false};
}

// A body of 0.5 x 0.5 x 1.8 m (Picture's box, scaled) walks 2.3 cm a frame to the right over open ground, 39 m from the nearest wall. The
// sky alone shines (Worker::Create gives its cube). From here every ring's half has over 100 pixels at frame 48; one material, for a tile in
// 16 has no base colour and shows no light: half of those pixels lay on one.
inline std::array<double, 2> SkyWalkPlace(uint32_t number) { return {-0.6 + (0.023 * number), -30.}; }
inline View SkyWalk() {
  return {.name = "sky_walk_even", .at = [](uint32_t number) {
            constexpr double SIDE = 0.5;
            const std::array<double, 2> at = SkyWalkPlace(number);
            BodyPose body;
            for (size_t axis = 0; axis < 3; ++axis) {
              const double scale = (axis == 1 ? 1.8 : SIDE) / BOX_SIZE[axis];
              body.rows[axis][axis] = static_cast<float>(scale);
              if (axis != 1) {
                body.rows[axis][3] = static_cast<float>(at[axis / 2] - (SIDE / 2.) - (BOX_CORNER[axis] * scale));
              }
            }
            return Moment{.camera = PictureCameraAt({0., 3., -33.}, 0., -0.74), .lamps = {}, .sun = false, .bodies = {body}};
          },
          .bounces = 0, .shade = false, .sky_first = true, .one_material = true};
}

inline const Form SHIPPED = {.name = "near1", .setting = Setting::SHIPPED};

// A device, a picture and their stage for one thread.
struct Worker {
  std::unique_ptr<Gpu> gpu;
  std::unique_ptr<Picture> picture;
  std::unique_ptr<Stage> stage;
  std::unique_ptr<PairTest> pairs;
  std::vector<ComPtr<ID3D12Resource>> room;  // LastSceneWater::Fill's

  bool Create(const std::string& repository, const std::string& dxc, const std::string& include, const std::string& part) {
    gpu = std::make_unique<Gpu>();
    if (!gpu->Create(dxc)) return false;
    picture = std::make_unique<Picture>(gpu.get(), repository, include);
    if (part.starts_with("body_last_way")) {
      // The picture's edge holds the mean colour as the base colour guide does (PICTURE_EVEN_HITS). A mean the guide holds exactly: else a
      // hit the eye's step takes off the screen changes its colour, by up to 1.7 %.
      picture->hit_colour = EVEN_MEAN;
    }
    stage = std::make_unique<Stage>(gpu.get(), picture.get(), repository);
    pairs = std::make_unique<PairTest>(gpu.get(), picture.get(), stage.get(), repository, include, "patterns");
    if (part == "sky_walk" || FadePlays::Has(part)) {
      picture->sky_cube = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    }
    if (LastSceneWater::Has(part)) return LastSceneWater::Fill(gpu.get(), repository, picture.get(), &room, part == "body_last_water_bent");
    const bool edge = part == "edge" || part == "board" || part == "pair_edge";
    return edge ? picture->CreateSoftEdge(part == "board") : picture->Create();
  }
};

class ReuseTest {
 public:
  ReuseTest(const std::vector<Worker>& workers, std::string part) : picture_(workers[0].picture.get()), part_(std::move(part)), stage_(*workers[0].stage), pairs_(*workers[0].pairs), crew_(StagesOf(workers)) {}

  void Run() {
    if ((part_.starts_with("pair") || FadePlays::Has(part_)) && !pairs_.Ready()) return Check(false, "patterns\\ (make_patterns.py)");
    if (part_ == "truth") {
      SumsAlike();
    }
    if (BodyPlays::Has(part_)) {
      Ended(BodyPlays(&crew_, &stage_, part_).Run(), part_ + ": the plays");
    }
    if (FadePlays::Has(part_)) {
      Ended(FadePlays(&crew_, &stage_, part_).Run({Still(), Walk("walk", 0.023)}), part_ + ": the plays");
    }
    if (part_ == "price") {
      Price();
    }
    if (part_ == "still") {
      StillPlays();
    }
    if (part_ == "edge") {
      EdgePlays();
    }
    if (part_ == "walk") {
      WalkPlays(Walk("walk", 0.023));
    }
    if (part_ == "horse") {
      WalkPlays(Walk("horse", 0.1));
    }
    if (part_ == "walk_steady") {
      WalkPlays(Walk("walk_steady", 0.023, 0.));
    }
    if (part_ == "horse_steady") {
      WalkPlays(Walk("horse_steady", 0.1, 0.), {24, 36, 48}, STEADY_STARTS);
    }
    // Which of the two motions takes the base's light: the camera's or the box's.
    if (part_ == "one_motion") {
      WalkPlays(Walk("only_camera", 0., 0.), {36}, 32);
      WalkPlays(Walk("only_box", 0.023, 0., 0.), {36}, 32);
    }
    if (part_ == "boost") {
      Boost();
    }
    if (part_ == "sky_walk") {
      SkyShade();
    }
    if (part_ == "lag") {
      Lag();
    }
    if (part_ == "board") {
      BoardTrails();
    }
    if (part_ == "pairs") {
      pairs_.Partners();
      pairs_.MovesAndPick(Walk("horse", 0.1));
      pairs_.Colour(Walk("horse", 0.1), Above());
    }
    if (part_ == "pair_still") {
      PairsStill();
    }
    if (part_ == "pair_alone") {
      PairsAlone();
    }
    if (part_ == "pair_even") {
      PairsCount(StillEven());
    }
    if (part_ == "pair_above") {
      PairsCount(Above());
    }
    if (part_ == "pair_edge") {
      PairsEdge();
    }
    if (part_ == "pair_fresh") {
      PairsFresh();
    }
    if (part_ == "pair_walk") {
      PairsWalk(Walk("walk", 0.023), ArmsAndTwoMore());
    }
    if (part_ == "pair_horse") {
      PairsWalk(Walk("horse", 0.1), ArmsAndTwoMore());
    }
    if (part_ == "pair_walk_steady") {
      PairsWalk(Walk("walk_steady", 0.023, 0.), ArmsAndTwoMore());
    }
    if (part_ == "pair_horse_steady") {
      PairsWalk(Walk("horse_steady", 0.1, 0.), {Pair(1), Pair(3)}, STEADY_STARTS);
    }
  }

  bool Paused() const { return crew_.Paused(); }

 private:
  static std::vector<Stage*> StagesOf(const std::vector<Worker>& workers) {
    std::vector<Stage*> stages;
    for (const Worker& worker : workers) stages.push_back(worker.stage.get());
    return stages;
  }

  // A part's end, but not where its next run goes on.
  void Ended(bool ran, const std::string& text) const {
    if (!ran) {
      tw_test::PartStopped(text);
    }
    if (ran || !crew_.Paused()) {
      Check(ran, text);
    }
  }

  // The card's sum of 64 frames against the same 64 read back and added here.
  void SumsAlike() {
    constexpr uint32_t FRAMES = 64;
    std::vector<Row4> here(size_t{PICTURE_PIXELS} * 2);
    std::vector<Row4> without(here.size());
    const std::vector<Row4> card = stage_.Truth(Still(), 0, FRAMES, [&](uint32_t frame) {
      const std::vector<Row4> shown = picture_->Bounce();
      for (size_t pixel = 0; pixel < shown.size(); ++pixel) {
        const size_t at = (pixel * 2) + ((frame >> 2) & 1u);
        const float luminance = (shown[pixel][0] * 0.2126f) + (shown[pixel][1] * 0.7152f) + (shown[pixel][2] * 0.0722f);
        const Row4 light = {shown[pixel][0], shown[pixel][1], shown[pixel][2], luminance * luminance};
        for (size_t channel = 0; channel < 4; ++channel) {
          here[at][channel] += light[channel];
          if (frame != 17) {
            without[at][channel] += light[channel];
          }
        }
      }
      return true;
    });
    if (card.size() != here.size()) return Check(false, "T3: the frames");
    const auto off = [&](const std::vector<Row4>& sum) {
      double worst = 0.;
      for (size_t entry = 0; entry < sum.size(); ++entry) {
        for (size_t channel = 0; channel < 4; ++channel) {
          const double apart = std::abs(double{card[entry][channel]} - sum[entry][channel]) / std::max(std::abs(double{sum[entry][channel]}), 1e-6);
          if (!std::isfinite(apart)) return std::nan("");  // neither the bar nor its control passes
          worst = std::max(worst, apart);
        }
      }
      return worst;
    };
    double light = 0.;
    for (const Row4& entry : here) light += Luminance(entry);
    Check(light > 0. && off(here) <= 1e-6, std::format("T3: {} frames' light summed on the card is the processor's sum, at most {:.2g} of it off (mean {:.4f})", FRAMES, off(here), light / FRAMES / PICTURE_PIXELS));
    Check(off(without) > 1e-3, std::format("T3 control: one frame left out is told apart ({:.2g})", off(without)));
  }

  void Price() {
    const auto clock = [&](const std::string& what, uint32_t frames, const std::function<bool()>& run) {
      const auto begin = std::chrono::steady_clock::now();
      const bool ran = run();
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
      Check(ran, std::format("price: {}: {:.2f} ms a frame", what, 1000. * seconds / frames));
    };
    const auto look = [](uint32_t, Chain*) { return true; };
    clock("a truth's frame, all stages", 2048, [&] {
      std::vector<Row4> sums(size_t{PICTURE_PIXELS} * 2);
      return crew_.Sum(Still(), 0, &sums, 2048);
    });
    clock("near1, all stages", 64 * 32, [&] { return crew_.Each(32, [&](Stage* stage, uint32_t start) { return stage->Play(Still(), {.name = "near1"}, start, 64, look); }); });
    // Each twice: the first run compiles.
    for (int turn = 0; turn < 2; ++turn) {
      clock("a truth's frame", 64, [&] { return !stage_.Truth(Still(), 0, 64).empty(); });
      for (const uint32_t neighbours : {1u, 8u}) {
        const Form form = {.name = std::format("near{}", neighbours), .neighbours = neighbours};
        clock(form.name, 64, [&] { return stage_.Play(Still(), form, 0, 64, look); });
      }
      clock("near1, walking", 64, [&] { return stage_.Play(Walk("walk", 0.1), {.name = "near1"}, 0, 64, look); });
    }
  }

  static Form NearForm(Setting setting, uint32_t neighbours) { return {.name = std::format("near{}", neighbours), .setting = setting, .neighbours = neighbours}; }
  static Form Unshadowed() { return {.name = "unshadowed", .defines = {"MUTANT_BRIDGE_VIS_1"}}; }

  // Still picture: the base curve in both settings (16 samples = 2 starts x 8 frames), the light's A / A and its control.
  void StillPlays() {
    Plays plays(&crew_, part_);
    plays.Line("view name=still clock=moves");
    if (!plays.SaveTruth("still_truth", crew_.Truth(Still(), 0))) return Ended(false, "still: the truth");
    plays.Line(std::format("truth view=still file=still_truth.npy paths={},{}", TRUTH_FRAMES / 2, TRUTH_FRAMES / 2));
    bool ran = true;
    for (const Setting setting : {Setting::SHIPPED, Setting::UNBIASED}) {
      for (const uint32_t neighbours : {1u, 2u, 3u, 4u, 6u, 8u}) ran = ran && plays.Frames(Still(), NearForm(setting, neighbours), 0, StartsFrom(0, 2), 40, 40, 8);
      ran = ran && plays.Frames(Still(), NearForm(setting, 1), 1, StartsFrom(2, 2), 40, 40, 8);
    }
    ran = ran && plays.Frames(Still(), Unshadowed(), 0, StartsFrom(0, 2), 40, 40, 8);
    for (const char* line : {"judge bar=A view=still setting=u arm=near1", "judge bar=A view=still setting=u arm=near4", "judge bar=A view=still setting=u arm=unshadowed expect=FAIL", "judge bar=C view=still setting=s arm=near4 report=1", "judge bar=C view=still setting=u arm=near4 report=1"}) plays.Line(line);
    Ended(ran, "still: the plays");
  }

  // The soft edge: each start the mean of frames 40 to 103. Bar B asks for errors of 0.33 % a band and 0.125 pixel of the edge's middle.
  // 40 starts left up to 0.42 % and 0.18 pixel, and the truth's own 4,096 frames 0.126: no number of starts was enough beside them.
  static constexpr uint32_t EDGE_STARTS = 160;
  static constexpr uint32_t EDGE_TRUTH_FRAMES = 4 * TRUTH_FRAMES;
  void EdgePlays() {
    Plays plays(&crew_, part_);
    plays.Line("view name=edge edge=rows");
    if (!plays.SaveTruth("edge_truth", crew_.Truth(Edge(false), 0, EDGE_TRUTH_FRAMES)) || !plays.SaveTruth("edge_open", crew_.Truth(Edge(true), 0, EDGE_TRUTH_FRAMES))) return Ended(false, "edge: the truths");
    plays.Line(std::format("truth view=edge file=edge_truth.npy without=edge_open.npy paths={},{}", EDGE_TRUTH_FRAMES / 2, EDGE_TRUTH_FRAMES / 2));
    const bool ran = plays.Mean(Edge(false), NearForm(Setting::UNBIASED, 1), 0, StartsFrom(0, EDGE_STARTS), 40, 103) && plays.Mean(Edge(false), NearForm(Setting::SHIPPED, 1), 0, StartsFrom(0, EDGE_STARTS), 40, 103)
                     && plays.Mean(Edge(false), Unshadowed(), 0, StartsFrom(0, EDGE_STARTS), 40, 103);
    // As it ships NVIDIA's own form gives up light in a soft edge: a report, the measure of the shipped pairs (PairsEdge).
    for (const char* line : {"judge bar=B view=edge setting=u arm=near1", "judge bar=B view=edge setting=s arm=near1 report=1", "judge bar=B view=edge setting=u arm=unshadowed expect=FAIL"}) plays.Line(line);
    Ended(ran, "edge: the plays");
  }

  // The walking body: frames 24, 36 and 48 of each start, against their own truths. 64 starts leave bar M's margin over 3 % in all
  // but 9 to 12 tiles, 128 under it in 12 or more.
  static constexpr uint32_t WALK_STARTS = 128;
  // The bar has to see ground within 1 m of the horse that is 6 % too dark: 3.7 to 4.0 % of the truth's light there, on 154 to 202
  // pixels. ((5 + 3) x the spread of a start's difference / that)^2 starts: 5 = the bar's errors, 3 in hand. The first 128 starts said
  // 363 at most, these 384 say 401 (pair3, frame 24): 2.8 in hand there. With 384 it sees that ground in each of the three frames on
  // pair1 and on pair3, by 8.8 errors or more; 128 starts missed it at frame 36.
  static constexpr uint32_t STEADY_STARTS = 384;
  void WalkPlays(const View& view, const std::vector<uint32_t>& judged = {24, 36, 48}, uint32_t starts = WALK_STARTS) {
    Plays plays(&crew_, view.name);
    for (const uint32_t frame : judged) {
      const std::string name = std::format("{}_{}", view.name, frame);
      if (!plays.SaveTruth(name + "_truth", crew_.Truth(view, frame))) return Ended(false, view.name + ": the truth");
      // The view as it stands at that frame: one more frame of it here.
      if (stage_.Truth(view, frame, 1).empty()) return Ended(false, view.name + ": the regions");
      const std::vector<uint8_t> regions = stage_.Regions(view.at(frame).box);
      Stack labels("planes\\" + name + "_regions.npy", std::format("{}, {}", PICTURE_HEIGHT, PICTURE_WIDTH), "|u1");
      labels.Add(regions.data(), regions.size());
      plays.Line(std::format("view name={} regions={}_regions.npy names=front,back,ground,rest", name, name));
      plays.Line(std::format("truth view={} file={}_truth.npy paths={},{}", name, name, TRUTH_FRAMES / 2, TRUTH_FRAMES / 2));
    }
    const bool ran = plays.Frames(view, NearForm(Setting::UNBIASED, 1), 0, StartsFrom(0, starts), judged[0], 12, static_cast<uint32_t>(judged.size()), true)
                     && plays.Frames(view, NearForm(Setting::UNBIASED, 1), 1, StartsFrom(starts, starts / 2), judged[0], 12, static_cast<uint32_t>(judged.size()), true)
                     && plays.Frames(view, Unshadowed(), 0, StartsFrom(0, starts), judged[0], 12, static_cast<uint32_t>(judged.size()), true);
    for (const uint32_t frame : judged) plays.Line(std::format("judge bar=M view={}_{} setting=u arm=unshadowed report=1", view.name, frame));
    Ended(ran, view.name + ": the plays");
  }

  // R-2564 step 0a: NVIDIA's shipped form with 4 and with 8 neighbours where the history was lost: the noise of freshly
  // uncovered pixels, 1 to 8 frames after. The variance over the starts, over (truth + a tenth of its mean) squared. Behind a walking
  // box it is no test: NVIDIA's rule picks none of those pixels, its search still finds the ground's history.
  void Boost() {
    constexpr uint32_t STARTS = 16;
    constexpr uint32_t LAST = STEP_ASIDE + 7;  // the plays' last frame
    const View view = Uncovered();
    const std::vector<Row4> sum = crew_.Truth(view, STEP_ASIDE);
    if (sum.empty()) return Ended(false, "boost: the truth");
    std::vector<double> truth(PICTURE_PIXELS);
    for (size_t pixel = 0; pixel < truth.size(); ++pixel) truth[pixel] = (Luminance(sum[pixel * 2]) + Luminance(sum[(pixel * 2) + 1])) / TRUTH_FRAMES;
    std::vector<uint8_t> covered(PICTURE_PIXELS, 0);
    std::vector<uint8_t> fresh(PICTURE_PIXELS, 0);
    std::array<double, 9> picked = {};
    if (!stage_.Play(view, SHIPPED, 0, LAST + 1, [&](uint32_t number, Chain* chain) {
          const std::vector<Row4> positions = picture_->Positions();
          const std::array<float, 2> box = view.at(number).box;
          for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
            if (number < STEP_ASIDE) {
              covered[pixel] = Stage::OnBox(positions[pixel], box) ? 1 : 0;
            } else {
              fresh[pixel] = (covered[pixel] != 0 && !Stage::OnBox(positions[pixel], box) && truth[pixel] > 0.) ? 1 : 0;
            }
          }
          if (number < STEP_ASIDE) return true;
          const std::vector<Stored> kept = picture_->Reservoirs(chain->Slot());
          double all = 0.;
          double boosted = 0.;
          for (size_t pixel = 0; pixel < fresh.size(); ++pixel) {
            all += fresh[pixel];
            boosted += (fresh[pixel] != 0 && kept[pixel].Flag()) ? 1. : 0.;
          }
          picked[number + 1 - STEP_ASIDE] = boosted / std::max(all, 1.);
          return true;
        })) {
      return Ended(false, "boost: the pixels");
    }
    double mean = 0.;
    double lit = 0.;
    for (const double value : truth) {
      mean += value;
      lit += (value > 0.) ? 1. : 0.;
    }
    mean /= lit;
    // Noise by age: [4 or 8 neighbours][the first or the other starts].
    std::array<std::array<std::array<double, 9>, 2>, 2> noise = {};
    std::array<size_t, 9> pixels = {};
    for (size_t arm = 0; arm < 2; ++arm) {
      for (size_t set = 0; set < 2; ++set) {
        std::vector<std::array<double, 2>> sums(size_t{PICTURE_PIXELS} * 9);
        const Form form = {.name = "near1", .setting = Setting::SHIPPED, .uncovered_neighbours = arm == 0 ? 4u : 8u};
        std::mutex adding;
        const auto play = [&] {
          return crew_.Each(STARTS, [&](Stage* stage, uint32_t job) {
            return stage->Play(view, form, (static_cast<uint32_t>(set) * STARTS) + job, LAST + 1, [&](uint32_t number, Chain*) {
              if (number < STEP_ASIDE) return true;
              const std::vector<Row4> shown = stage->Shown()->Bounce();
              const std::scoped_lock lock(adding);
              for (size_t pixel = 0; pixel < shown.size(); ++pixel) {
                if (fresh[pixel] == 0) continue;
                std::array<double, 2>& entry = sums[(pixel * 9) + (number + 1 - STEP_ASIDE)];
                const double light = Luminance(shown[pixel]) / (truth[pixel] + (0.1 * mean));
                entry[0] += light;
                entry[1] += light * light;
              }
              return true;
            });
          });
        };
        if (!crew_.Kept(std::format("boost_{}_{}_{}", view.name, arm, set), &sums, play)) return Ended(false, "boost: the plays");
        pixels.fill(0);
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          for (size_t of_age = 1; of_age <= 8; ++of_age) {
            if (fresh[pixel] == 0) continue;
            const std::array<double, 2>& entry = sums[(pixel * 9) + of_age];
            ++pixels[of_age];
            noise[arm][set][of_age] += ((entry[1] / STARTS) - (entry[0] / STARTS * entry[0] / STARTS)) * STARTS / (STARTS - 1);
          }
        }
        for (size_t of_age = 1; of_age <= 8; ++of_age) noise[arm][set][of_age] /= static_cast<double>(std::max<size_t>(pixels[of_age], 1));
      }
    }
    size_t lower = 0;
    bool numbers = true;
    for (size_t of_age = 1; of_age <= 8; ++of_age) {
      const double four = (noise[0][0][of_age] + noise[0][1][of_age]) / 2.;
      const double eight = (noise[1][0][of_age] + noise[1][1][of_age]) / 2.;
      const double floor = std::max(std::abs(noise[0][0][of_age] - noise[0][1][of_age]), std::abs(noise[1][0][of_age] - noise[1][1][of_age]));
      lower += (four - eight > floor) ? 1 : 0;
      numbers = numbers && AllNumbers(std::array{four, eight, floor});
      std::printf("     %s, frame %zu after: %zu pixels, %.1f %% picked by the rule, noise with 4 neighbours %.4f, with 8 %.4f (x %.3f), A / A %.4f: %s\n", view.name.c_str(), of_age, pixels[of_age], 100. * picked[of_age], four, eight, eight / four, floor, (four - eight > floor) ? "lower" : "not lower");
    }
    Check(numbers && pixels[1] > 0 && picked[1] > 0., std::format("R-2564 step 0a, raw, {}: with 8 neighbours lower in {} of 8 frames (the bar asks 2)", view.name, lower));
  }

  // R-2565 step 0: the light of a source that goes off at frame 60, above what stays without it, by frame. NVIDIA's shipped form.
  void Lag() {
    constexpr uint32_t OFF = 60;
    constexpr uint32_t FRAMES = OFF + 91;
    constexpr uint32_t STARTS = 8;
    const auto room = [](const std::string& name, bool sun, uint32_t off) {
      return View{.name = name, .at = [sun, off](uint32_t number) {
                    const bool on = number < off;
                    return Moment{.camera = FirstCamera(), .lamps = {(sun || on) ? 1.f : 0.f, 1.f, 1.f}, .sun = !sun || on};
                  }};
    };
    for (const bool sun : {true, false}) {
      const std::string source = sun ? "the sun" : "a lamp";
      // The light a frame: with the source to frame 60, and without it from the first.
      std::array<std::vector<double>, 2> light;
      for (size_t off = 0; off < 2; ++off) {
        light[off].resize(FRAMES);
        std::mutex adding;
        const auto play = [&] {
          return crew_.Each(STARTS, [&](Stage* stage, uint32_t start) {
            return stage->Play(room("lag", sun, off == 0 ? OFF : 0), SHIPPED, start, FRAMES, [&](uint32_t number, Chain*) {
              const std::vector<Row4> shown = stage->Shown()->Bounce();
              const std::scoped_lock lock(adding);
              for (const Row4& pixel : shown) light[off][number] += Luminance(pixel) / PICTURE_PIXELS / STARTS;
              return true;
            });
          });
        };
        if (!crew_.Kept(std::format("lag_{}_{}", sun ? "sun" : "lamp", off), &light[off], play)) return Ended(false, "lag: the plays");
      }
      const auto mean = [](const std::vector<double>& values, uint32_t first, uint32_t last) {
        double sum = 0.;
        for (uint32_t number = first; number <= last; ++number) sum += values[number];
        return sum / (last - first + 1);
      };
      const double lit = mean(light[0], 40, OFF - 1);
      const double dark = mean(light[1], 40, FRAMES - 1);
      std::string left;
      double after_eight = 0.;
      for (const uint32_t after : {1u, 4u, 8u, 20u, 40u, 60u, 90u}) {
        const double share = (light[0][OFF - 1 + after] - dark) / (lit - dark);
        if (after == 8) {
          after_eight = share;
        }
        left += std::format(" {} frames {:.1f} %", after, 100. * share);
      }
      Check(lit > dark * 1.02 && AllNumbers(light[0]) && AllNumbers(light[1]), std::format("R-2565 step 0: {} off ({:.1f} % of the light): left after{}: {}", source, 100. * (lit - dark) / lit, left, after_eight <= 0.05 ? "at most 5 % after 8 frames" : "MORE than 5 % after 8 frames"));
    }
  }

  // R-2801's H-8: the sky's shade of a walking body against the exact light of the same frame, in rings of half a metre on the ground around
  // it, the half behind it and the half before it. Judged is the form with last frame's scene (Falcor's option for moving scenes, R-2735):
  // every share a number, at most 1 % and four errors off, its error at most 1 % (4 % in the nearest ring). Its faults: the same kernels
  // without last frame's scene, and the neighbours' paths joined without their shadow ray.
  // RTXDI's own form is told, not judged: its temporal pass asks today's scene how likely last frame was to make a path (spec:rtxdi-lib@
  // b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:244, :353), so a sky the body has just uncovered counts as known, and comes in over
  // its 20 frames of history (spec:rtxdi@fdbd9b3:Doc/NoiseAndBias.md:55 "darkening bias when things are moving").
  void SkyShade() {
    constexpr uint32_t FRAME = 48;
    constexpr size_t PARTS = 8;  // four rings, the half behind the body first
    const View view = SkyWalk();
    const std::vector<Row4> sum = crew_.Truth(view, FRAME);
    // The view as it stands at that frame: one more frame of it here.
    if (sum.empty() || stage_.Truth(view, FRAME, 1).empty()) return Ended(false, "sky_walk: the truth");
    std::vector<size_t> part_of(PICTURE_PIXELS, PARTS);
    std::array<double, PARTS> truth = {};
    std::array<size_t, PARTS> pixels = {};
    const std::vector<Row4> positions = picture_->Positions();
    const std::array<double, 2> body = SkyWalkPlace(FRAME);
    for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
      const Row4& at = positions[pixel];
      const double x = at[0] - body[0];
      const size_t ring = static_cast<size_t>(std::hypot(x, at[2] - body[1]) / 0.5);
      if (!(at[3] > 0.f) || at[1] > 0.01f || ring >= PARTS / 2) continue;
      const double light = (Luminance(sum[pixel * 2]) + Luminance(sum[(pixel * 2) + 1])) / TRUTH_FRAMES;
      part_of[pixel] = (ring * 2) + (x > 0. ? 1 : 0);
      truth[part_of[pixel]] += light;
      pixels[part_of[pixel]] += (light > 0.) ? 1 : 0;
    }
    Form unshadowed = BodyPlays::Anew();
    unshadowed.name = "anew_unshadowed";
    unshadowed.defines = Unshadowed().defines;
    enum class Bar : uint8_t { GOOD,
                               FAULT,
                               TOLD };
    struct Judged {
      Form form;
      Bar bar;
      const char* what;
    };
    for (const Judged& judged : {Judged{BodyPlays::Anew(), Bar::GOOD, ""}, Judged{BodyPlays::Anew(false), Bar::FAULT, " control, without last frame's scene"}, Judged{unshadowed, Bar::FAULT, " control, no shadow ray"},
                                 Judged{NearForm(Setting::UNBIASED, 1), Bar::TOLD, " RTXDI's unbiased (told)"}, Judged{SHIPPED, Bar::TOLD, " as shipped (told)"},
                                 Judged{BodyPlays::Anew(true, Setting::SHIPPED), Bar::TOLD, " with last frame's scene as shipped (told)"}}) {
      const Form& form = judged.form;
      const uint32_t starts = (judged.bar == Bar::GOOD) ? 128 : 64;
      std::vector<double> light(size_t{starts} * PARTS);  // by start
      const auto play = [&] {
        return crew_.Each(starts, [&](Stage* stage, uint32_t start) {
          return stage->Play(view, form, start, FRAME + 1, [&](uint32_t number, Chain*) {
            if (number != FRAME) return true;
            const std::vector<Row4> picture = stage->Shown()->Bounce();
            for (size_t pixel = 0; pixel < picture.size(); ++pixel) {
              if (part_of[pixel] < PARTS) {
                light[(size_t{start} * PARTS) + part_of[pixel]] += Luminance(picture[pixel]);
              }
            }
            return true;
          });
        });
      };
      if (!crew_.Kept(std::format("{}_{}_{}", view.name, form.name, static_cast<char>(form.setting)), &light, play)) return Ended(false, "sky_walk: the plays");
      std::string text;
      size_t off = 0;
      bool numbers = true;
      bool enough = true;
      for (size_t part = 0; part < PARTS; ++part) {
        double mean = 0.;
        double square = 0.;
        for (uint32_t start = 0; start < starts; ++start) {
          const double value = light[(size_t{start} * PARTS) + part] / truth[part];
          mean += value / starts;
          square += value * value / starts;
        }
        const double error = std::sqrt(std::max(square - (mean * mean), 0.) / (starts - 1));
        off += (std::abs(mean - 1.) > 0.01 + (4. * error)) ? 1 : 0;
        enough = enough && (judged.bar != Bar::GOOD || error <= (part < 2 ? 0.04 : 0.01));
        numbers = numbers && AllNumbers(std::array{mean, error});
        text += std::format("; {:.1f} m {}: {:+.2f} % (error {:.2f} %, {} pixels)", 0.5 * static_cast<double>((part / 2) + 1), (part % 2 == 0) ? "behind" : "before", 100. * (mean - 1.), 100. * error, pixels[part]);
      }
      Check(numbers && (judged.bar == Bar::TOLD || (judged.bar == Bar::FAULT ? off != 0 : (enough && off == 0))),
            std::format("H-8{}: the sky's shade of a walking body, {}{}{} of {} parts over 1 % and four errors{}", judged.what, numbers ? "" : "NOT NUMBERS, ", enough ? "" : "TOO FEW STARTS, ", off, PARTS, text));
    }
    Check(std::ranges::all_of(pixels, [](size_t count) { return count >= 100; }), "H-8: every part has its pixels with light");
  }

  // R-2565 step 0: how far a walking board's shadow in the bounce light trails behind the truth of the same frame.
  void BoardTrails() {
    constexpr uint32_t STARTS = 64;
    const auto columns = [](const std::vector<double>& light) {
      std::vector<double> sums(PICTURE_WIDTH);
      for (size_t pixel = 0; pixel < light.size(); ++pixel) sums[pixel % PICTURE_WIDTH] += light[pixel];
      return sums;
    };
    const auto truth = [&](const View& view) {
      std::vector<double> light(PICTURE_PIXELS);
      const std::vector<Row4> sum = crew_.Truth(view, BOARD_END);
      if (sum.empty()) return std::vector<double>{};
      for (size_t pixel = 0; pixel * 2 < sum.size(); ++pixel) light[pixel] = (Luminance(sum[pixel * 2]) + Luminance(sum[(pixel * 2) + 1])) / TRUTH_FRAMES;
      return columns(light);
    };
    const std::vector<double> open = truth(Board("board_open", 0., true));
    const std::vector<double> here = truth(Board("board", 0., false));
    const std::vector<double> between = truth(Board("board_between", -5. * BOARD_STEP, false));
    const std::vector<double> back = truth(Board("board_before", -10. * BOARD_STEP, false));
    if (open.empty() || here.empty() || between.empty() || back.empty()) return Ended(false, "board: the truths");
    std::array<std::vector<double>, 2> shown;
    for (uint32_t half = 0; half < 2; ++half) {
      std::vector<double> part(PICTURE_PIXELS);
      std::mutex adding;
      const auto play = [&] {
        return crew_.Each(STARTS / 2, [&](Stage* stage, uint32_t start) {
          return stage->Play(Board("board", 0., false), SHIPPED, (half * STARTS / 2) + start, BOARD_END + 1, [&](uint32_t number, Chain*) {
            if (number != BOARD_END) return true;
            const std::vector<Row4> picture = stage->Shown()->Bounce();
            const std::scoped_lock lock(adding);
            for (size_t pixel = 0; pixel < picture.size(); ++pixel) part[pixel] += Luminance(picture[pixel]) / (STARTS / 2);
            return true;
          });
        });
      };
      if (!crew_.Kept(std::format("board_shown_{}", half), &part, play)) return Ended(false, "board: the plays");
      shown[half] = columns(part);
    }
    // Columns as a share of the open floor's light, one of the truth's and one of what the truth changed by in ten frames: the last
    // is the trail over those frames' way. The shadow is metres wide, the floor's normals make a pattern that does not walk with it:
    // the shift of a whole profile that fits best reads 0.07 m for a planted 0.23 m.
    const auto trail = [&](const std::vector<double>& seen) {
      std::array<std::array<double, 4>, 3> sums = {};
      for (size_t at = 0; at < seen.size(); ++at) {
        const std::array<double, 4> terms = {open[at], here[at], back[at] - here[at], seen[at]};
        for (size_t row = 0; row < 3; ++row) {
          for (size_t column = 0; column < 4; ++column) sums[row][column] += terms[row] * terms[column] / open[at];
        }
      }
      for (size_t pivot = 0; pivot < 2; ++pivot) {
        for (size_t row = pivot + 1; row < 3; ++row) {
          const double factor = sums[row][pivot] / sums[pivot][pivot];
          for (size_t column = pivot; column < 4; ++column) sums[row][column] -= factor * sums[pivot][column];
        }
      }
      return sums[2][3] / sums[2][2] * 10. * BOARD_STEP;
    };
    const double planted = trail(between);
    Check(std::abs(planted - (5. * BOARD_STEP)) <= 0.03, std::format("R-2565 step 0 control: the truth of five frames before trails by {:.3f} m (planted {:.3f} m)", planted, 5. * BOARD_STEP));
    const std::array<double, 2> trails = {trail(shown[0]), trail(shown[1])};
    const double trailing = (trails[0] + trails[1]) / 2.;
    Check(AllNumbers(trails), std::format("R-2565 step 0: the walking board's shadow trails by {:.2f} m (32 starts each: {:.2f} and {:.2f}): {}", trailing, trails[0], trails[1], std::abs(trailing - 0.25) <= std::abs(trails[0] - trails[1]) ? "undecided against 0.25 m" : (trailing < 0.25 ? "less than 0.25 m" : "NOT less than 0.25 m")));
  }

  static Form Alone(Form form) {
    form.arm = PtArm::SPATIAL_ONLY;
    return Named(form, form.name + "_alone");
  }
  static Form Pair(uint32_t partners, bool near_reach = false, Setting setting = Setting::UNBIASED) { return PairTest::PairForm(partners, near_reach, setting); }
  static Form Named(Form form, const std::string& name) {
    form.name = name;
    form.no_word = true;
    return form;
  }
  // Partners one way only, whose slots hold another path than the pick takes them for.
  static Form OneWay() {
    Form form = Named(Pair(1), "one_way");
    form.defines = form.move_defines = {"MUTANT_PAIR_ONE_WAY"};
    return form;
  }

  // P-4 with both passes, and a first look at the error against the moves a pixel.
  void PairsStill() {
    Plays plays(&crew_, part_);
    bool ran = true;
    for (const Setting setting : {Setting::UNBIASED, Setting::SHIPPED}) {
      for (const uint32_t partners : {1u, 3u}) {
        for (const bool near_reach : {false, true}) {
          const Form form = Pair(partners, near_reach, setting);
          ran = ran && plays.Frames(Still(), form, 0, StartsFrom(0, 2), 40, 40, 8);
          if (setting == Setting::UNBIASED) {
            plays.Line("judge bar=A view=still setting=u arm=" + form.name);
          }
          plays.Line(std::format("judge bar=C view=still setting={} arm={} report=1", static_cast<char>(setting), form.name));
        }
      }
    }
    ran = ran && plays.Frames(Still(), OneWay(), 0, StartsFrom(0, 2), 40, 40, 8);
    plays.Line("judge bar=A view=still setting=u arm=one_way expect=FAIL");
    Ended(ran, "P-4: the plays");
  }
  // P-4 with the spatial pass alone: no frame hangs on another, so 64 frames in a row are 64 samples.
  void PairsAlone() {
    Plays plays(&crew_, part_);
    bool ran = plays.Frames(Still(), Alone(NearForm(Setting::UNBIASED, 1)), 0, StartsFrom(4, 1), 0, 1, 64) && plays.Frames(Still(), Alone(NearForm(Setting::UNBIASED, 1)), 1, StartsFrom(5, 1), 0, 1, 64);
    for (const Form& form : {Pair(1), Pair(3), Pair(1, true), Pair(3, true), OneWay()}) {
      ran = ran && plays.Frames(Still(), Alone(form), 0, StartsFrom(4, 1), 0, 1, 64);
      plays.Line(std::format("judge bar=A view=still setting=u arm={}_alone base=near1_alone{}", form.name, form.name == "one_way" ? " expect=FAIL" : ""));
    }
    Ended(ran, "P-4 alone: the plays");
  }
  // P-4 on a view of its own where a partner counts more often, both passes and the spatial one alone. Its control, the moves without
  // their change of density, is seen where the materials are one.
  void PairsCount(const View& view) {
    Plays plays(&crew_, part_);
    plays.Line(std::format("view name={} clock=moves", view.name));
    if (!plays.SaveTruth(view.name + "_truth", crew_.Truth(view, 0))) return Ended(false, "P-4: the truth");
    plays.Line(std::format("truth view={} file={}_truth.npy paths={},{}", view.name, view.name, TRUTH_FRAMES / 2, TRUTH_FRAMES / 2));
    const Form base = NearForm(Setting::UNBIASED, 1);
    bool ran = plays.Frames(view, base, 0, StartsFrom(0, 2), 40, 40, 8) && plays.Frames(view, base, 1, StartsFrom(2, 2), 40, 40, 8) && plays.Frames(view, Alone(base), 0, StartsFrom(4, 1), 0, 1, 64)
               && plays.Frames(view, Alone(base), 1, StartsFrom(5, 1), 0, 1, 64);
    std::vector<Form> forms = {Pair(1), Pair(3)};
    if (view.one_material) {
      forms.push_back(Named(Pair(3), "pair3_even_density"));
      forms.back().move_defines = {"MUTANT_PAIR_JACOBIAN_1"};
    }
    for (const Form& form : forms) {
      ran = ran && plays.Frames(view, form, 0, StartsFrom(0, 2), 40, 40, 8) && plays.Frames(view, Alone(form), 0, StartsFrom(4, 1), 0, 1, 64);
      const std::string_view expect = (form.name == "pair3_even_density" ? " expect=FAIL" : "");
      plays.Line(std::format("judge bar=A view={} setting=u arm={}{}", view.name, form.name, expect));
      plays.Line(std::format("judge bar=A view={} setting=u arm={}_alone base=near1_alone{}", view.name, form.name, expect));
    }
    Ended(ran, "P-4: the plays");
  }
  // P-5: the soft edge, and without the moves' shadow rays. The temporal pass's shadow test changes no bit where nothing moves (a
  // path of the same pixel is as visible as it was): P-10 leaves it out instead. The shipped setting is a report: its measure, the
  // same setting's near1, has no whole edge in the picture.
  void PairsEdge() {
    Plays plays(&crew_, part_);
    bool ran = true;
    std::vector<Form> forms = {Pair(1), Pair(3), Pair(1, true), Pair(3, true), Pair(1, false, Setting::SHIPPED), Pair(3, false, Setting::SHIPPED)};
    forms.push_back(Named(Pair(1), "pair1_unshadowed"));
    forms.back().move_defines = {"MUTANT_BRIDGE_VIS_1"};
    for (const Form& form : forms) {
      ran = ran && plays.Mean(Edge(false), form, 0, StartsFrom(0, EDGE_STARTS), 40, 103);
      std::string_view mark;
      if (form.name == "pair1_unshadowed") {
        mark = " expect=FAIL";
      } else if (form.setting == Setting::SHIPPED) {
        mark = " report=1";
      }
      plays.Line(std::format("judge bar=B view=edge setting={} arm={}{}", static_cast<char>(form.setting), form.name, mark));
    }
    Ended(ran, "P-5: the plays");
  }
  // P-6: freshly uncovered ground 1, 2, 4 and 8 frames after, against NVIDIA's four neighbours there.
  void PairsFresh() {
    Plays plays(&crew_, part_);
    const View view = Uncovered();
    const std::vector<Row4> truth = crew_.Truth(view, STEP_ASIDE);
    if (!plays.SaveTruth("uncovered_truth", truth)) return Ended(false, "P-6: the truth");
    std::vector<uint8_t> fresh(PICTURE_PIXELS, 2);
    if (!stage_.Play(view, NearForm(Setting::UNBIASED, 1), 0, 1, [&](uint32_t, Chain*) {
          const std::vector<Row4> positions = picture_->Positions();
          for (size_t pixel = 0; pixel < fresh.size(); ++pixel) fresh[pixel] = Stage::OnBox(positions[pixel], {0.f, 0.f}) ? 1 : 2;
          return true;
        })) {
      return Ended(false, "P-6: the pixels");
    }
    Stack labels("planes\\uncovered_fresh.npy", std::format("{}, {}", PICTURE_HEIGHT, PICTURE_WIDTH), "|u1");
    labels.Add(fresh.data(), fresh.size());
    constexpr std::array<uint32_t, 4> AFTER = {1, 2, 4, 8};
    for (const uint32_t after : AFTER) {
      const std::string name = std::format("uncovered_{}", STEP_ASIDE - 1 + after);
      plays.Line(std::format("view name={} regions=uncovered_fresh.npy names=fresh,rest", name));
      plays.Line(std::format("truth view={} file=uncovered_truth.npy paths={},{}", name, TRUTH_FRAMES / 2, TRUTH_FRAMES / 2));
    }
    Form four = NearForm(Setting::UNBIASED, 1);
    four.uncovered_neighbours = 4;
    bool ran = plays.Frames(view, four, 0, StartsFrom(0, 32), STEP_ASIDE, 1, 8, true) && plays.Frames(view, four, 1, StartsFrom(32, 32), STEP_ASIDE, 1, 8, true);
    for (const uint32_t partners : {1u, 3u}) {
      ran = ran && plays.Frames(view, Pair(partners), 0, StartsFrom(0, 32), STEP_ASIDE, 1, 8, true);
      for (const uint32_t after : AFTER) plays.Line(std::format("judge bar=FRESH view=uncovered_{} setting=u arm=pair{}", STEP_ASIDE - 1 + after, partners));
    }
    Ended(ran, "P-6: the plays");
  }
  // P-10: bar M. The moves' shadow rays among last frame's things, and the temporal pass without its shadow test, change nothing the
  // bar sees in this room with 128 starts (at most 1.2 % on the face that trails): printed, no controls, not among the horse's 384
  // steady ones. The controls are reuse_judge.py's own cases.
  static std::vector<Form> ArmsAndTwoMore() {
    std::vector<Form> forms = {Pair(1), Pair(3)};
    forms.push_back(Named(Pair(1), "pair1_last_scene"));
    forms.back().move_in_last_scene = true;
    forms.push_back(Named(Pair(1), "pair1_untested"));
    forms.back().temporal_shadow_test = false;
    return forms;
  }
  void PairsWalk(const View& view, const std::vector<Form>& forms, uint32_t starts = WALK_STARTS) {
    Plays plays(&crew_, part_);
    bool ran = true;
    for (const Form& form : forms) {
      ran = ran && plays.Frames(view, form, 0, StartsFrom(0, starts), 24, 12, 3, true);
      for (const uint32_t frame : {24u, 36u, 48u}) plays.Line(std::format("judge bar=M view={}_{} setting=u arm={}", view.name, frame, form.name));
    }
    Ended(ran, "P-10: the plays");
  }

  Picture* picture_;
  std::string part_;
  Stage& stage_;
  PairTest& pairs_;
  Crew crew_;
};

}  // namespace tw_rt_pt

int main(int argc, char** argv) {
  using namespace tw_rt_pt;
  if (argc < 5) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include folder> truth | price | still | edge | walk | horse | sky_walk | walk_steady | horse_steady | one_motion | boost | lag | board | pairs | pair_even | pair_above | pair_still | pair_alone | pair_edge | pair_fresh | pair_walk | pair_horse | pair_walk_steady | pair_horse_steady | fade | fade_moves | fade_lamps | fade_pixel | fade_place | fade_wrapper | fade_new | fade_ask | fade_bits\n");
    return 2;
  }
  CreateDirectoryA("planes", nullptr);
  // Each worker is a device of its own, and the card gives every device its turn: with 16 a program beside this test got 0 to 8 % of
  // the card (12-27: nine plays of recorded frames ran out of time). With 4 it should get about a fifth: reckoned, not measured.
  constexpr size_t WORKERS = 4;
  const std::string part = argv[4];
  if (part == "bodies") {
    Gpu gpu;
    if (gpu.Create(argv[2])) {
      BodyTest(&gpu, argv[1], argv[3]).Run();
      gpu.PrintMessages();
    } else {
      Check(false, "the graphics card and DXC");
    }
    std::printf("%d FAIL\n", failures);
    return tw_test::AtTheEnd((failures == 0) ? 0 : 1);
  }
  std::vector<Worker> workers((part == "truth" || part == "pairs" || tw_test::TranslatesAhead()) ? 1 : WORKERS);
  std::atomic<bool> made = true;
  {
    std::vector<std::jthread> threads;
    for (Worker& worker : workers) {
      threads.emplace_back([&] {
        if (!worker.Create(argv[1], argv[2], argv[3], part)) {
          made = false;
        }
      });
    }
  }
  constexpr int CALL_AGAIN = 3;  // run.ps1's
  if (made) {
    ReuseTest test(workers, part);
    test.Run();
    workers[0].gpu->PrintMessages();
    if (test.Paused() && failures == 0) {
      std::printf("the next run goes on from here\n");
      return CALL_AGAIN;
    }
  } else {
    Check(false, "the graphics card, DXC and the scene");
  }
  std::printf("%d FAIL\n", failures);
  return tw_test::AtTheEnd((failures == 0) ? 0 : 1);
}
