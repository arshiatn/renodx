// Game's Own Mid Tones (R-2444): the mid tones of Attila's HDR picture against the game's own. The real t00 (tone_mapper.hlsli's
// S-curve) and t01 (hdr_to_screen.hlsli's colour matrix) in Rendering Mode PsychoV35, Hue Clip 0, against the same shaders' SDR
// branch (the game's formula), on the graphics card over 3840 x 2160, with tw_psychov35's device, chart and bindings.
// S-curve textures of the game's form S(x) = 3 (1 - x)^2 x low + 3 (1 - x) x^2 high + x^3 with bias 0.33 / 0.66 (a straight
// line), 0.2 / 1.0 and 0.8 / 0.8; colour matrices of contrast 1 and 1.24 about 0.5. Judged: every channel where the game's
// own output is not clipped (0.002 to 0.999). Bars (M1 to M4 R-2444's, all written before any data):
// - M0 the row off: t00 to t10, the light twins and the edge_hold copies (the last passes the 64-bit add-on draws) give the bits of the code before the row, in every Rendering Mode and output, at four sets of
//   sliders, over 24 stops and pixels with infinities, NaN and channels under 0; Rendering Mode SDR gives them with the row on too.
//   Its control: the row on changes the picture of every one of them in the HDR modes.
// - M1 the S-curve alone (t00's output): grey to 0.5 within 0.2 %, at 0.66 within 2.5 %.
// - M2 the colour matrix alone (t01, PsychoV35 taken out): the same.
// - M3 the whole chain with PsychoV35: grey and colours with every channel to 0.18 before and after the S-curve, within 0.2 %.
// - M4 (the control) a scene 2 % brighter fails M1 and M2.
// - M5 the sun and fire stay: grey and fire colours from 4 times white up, the whole chain with the row on within 1.5 % of its
//   luminance with it off (R-2444's maths: 0.9 % over the game's weathers; the test's curves are stronger).
// - M6 white itself (the review's, written before its data): grey 0.8, 1, 1.5 and 2 through t00 and through the matrix alone within
//   1 % of the roll-off's formula worked out here; a grey and fire ramps from 0.5 to 4 never fall by more than 0.1 % of their
//   luminance.
// The row off must fail M1, M2 and M3, and every planted fault its own bar.
// tests.exe <the repository's root> <the root of the code before the row>: their shaders, compiled here with the build's flags.
#define main psychov35_main
#include "test/tw_psychov35/tests.cpp"
#undef main

#include <format>
#include <fstream>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <semaphore>

namespace {

// A planted fault: `from` in the file `file` becomes `to`.
struct Fault {
  const char* name;
  const char* file;
  std::string from;
  std::string to;
  const char* bar;  // the one that must fail
};

// Every include from its own file's folder, as fxc finds them (D3DCompile's standard handler loses the nested ones: "./shared.h" of
// "../tone_mapper.hlsli").
class Includes final : public ID3DInclude {
 public:
  Includes(std::filesystem::path folder, const Fault* fault) : root_(std::move(folder)), fault_(fault) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, const char* name, const void* parent, const void** data, UINT* bytes) override {
    const std::filesystem::path path = (parent == nullptr ? root_ : files_.at(parent).folder) / name;
    std::ifstream file(path, std::ios::binary);
    if (!file) return E_FAIL;
    auto content = std::make_unique<std::string>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (fault_ != nullptr && path.filename() == fault_->file) {
      const size_t at = content->find(fault_->from);
      REQUIRE(at != std::string::npos && content->find(fault_->from, at + 1) == std::string::npos);
      content->replace(at, fault_->from.size(), fault_->to);
    }
    *data = content->data();
    *bytes = static_cast<UINT>(content->size());
    files_[*data] = {.folder = path.parent_path(), .content = std::move(content)};
    return S_OK;
  }
  HRESULT __stdcall Close(const void*) override { return S_OK; }

 private:
  struct File {
    std::filesystem::path folder;
    std::unique_ptr<std::string> content;
  };
  std::filesystem::path root_;
  const Fault* fault_;
  std::map<const void*, File> files_;
};

// `source` (lines before the shader's own include) + the add-on's shader `file`, with the build's flags (CMakeLists.txt) for its target.
Shader Compile(const std::filesystem::path& root, const std::string& file, const Fault* fault = nullptr, const std::string& source = "") {
  const std::string target = file.substr(file.find(".ps_") + 1, 6);
  const std::string text = source + "#include \"./" + file + "\"\n";
  const std::string major(1, target[3]);
  const std::array<D3D_SHADER_MACRO, 4> defines = {
      {{"__SHADER_TARGET_MAJOR", major.c_str()}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}, {nullptr, nullptr}}};
  Includes includes(root / "src/games/twattila", fault);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), "tests.hlsl", defines.data(), &includes, "main", target.c_str(),
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    std::printf("FAIL %s: %s\n", file.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled");
    std::exit(1);
  }
  const char* bytes = static_cast<const char*>(code->GetBufferPointer());
  Shader shader{.code = {bytes, bytes + code->GetBufferSize()}};
  REQUIRE(SUCCEEDED(device->CreatePixelShader(bytes, code->GetBufferSize(), nullptr, &shader.pixel)));
  REQUIRE(SUCCEEDED(D3DReflect(bytes, code->GetBufferSize(), IID_PPV_ARGS(&shader.reflection))));
  return shader;
}

// The same on another thread, four at once: the last passes take fxc seconds each.
std::shared_future<Shader> CompileLater(const std::filesystem::path& root, const std::string& file, const Fault* fault = nullptr, const std::string& source = "") {
  static std::counting_semaphore<4> compilers(4);
  return std::async(std::launch::async, [root, file, fault, source] {
    compilers.acquire();
    Shader shader = Compile(root, file, fault, source);
    compilers.release();
    return shader;
  });
}

constexpr const char* TONE_MAPPER = "shaders/t00_0x8BF6B657.ps_4_0.hlsl";
constexpr const char* HDR_TO_SCREEN = "shaders/t01_0x2C8169CA.ps_4_0.hlsl";
// Every shader that takes tone_mapper.hlsli (the light twins': what the 64-bit add-on draws with its traced bounce light) and
// hdr_to_screen.hlsli.
constexpr std::array<const char*, 6> TONE_MAPPERS = {
    TONE_MAPPER, "shaders/t09_0x95398068.ps_4_0.hlsl", "shaders/t10_0x6E20B0EF.ps_4_0.hlsl", "light_twin_tone_mapper_t00.ps_4_0.hlsl",
    "light_twin_tone_mapper_t09.ps_4_0.hlsl", "light_twin_tone_mapper_t10.ps_4_0.hlsl"};
constexpr std::array<const char*, 16> LAST_PASSES = {
    HDR_TO_SCREEN, "shaders/t02_0xFEA9F9E2.ps_4_0.hlsl", "shaders/t03_0xBA446301.ps_4_0.hlsl", "shaders/t04_0xB7FBF3E2.ps_4_0.hlsl",
    "shaders/t05_0xA2D88FCD.ps_5_0.hlsl", "shaders/t06_0xCC79C76F.ps_5_0.hlsl", "shaders/t07_0x836B7901.ps_5_0.hlsl",
    "shaders/t08_0xF42FDDC6.ps_5_0.hlsl", "edge_hold_tone_mapper_t01.ps_4_0.hlsl", "edge_hold_tone_mapper_t02.ps_4_0.hlsl",
    "edge_hold_tone_mapper_t03.ps_4_0.hlsl", "edge_hold_tone_mapper_t04.ps_4_0.hlsl", "edge_hold_tone_mapper_t05.ps_5_0.hlsl",
    "edge_hold_tone_mapper_t06.ps_5_0.hlsl", "edge_hold_tone_mapper_t07.ps_5_0.hlsl", "edge_hold_tone_mapper_t08.ps_5_0.hlsl"};

constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;

void Judge(bool passed, const std::string& line) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", line.c_str());
}

// M0 for one shader: the pixels with other bits than `before`'s where there must be none (two NaN are equal), and those the row
// changes in the HDR modes.
struct OffResult {
  int draws = 0;
  int different = 0;
  int changed_by_row = 0;
};

OffResult CompareOff(bool tone_mapper, const Shader& shader, const Shader& before) {
  struct Sliders {
    bool identity_grade;
    float peak, hue_clip, gamma_correction;
  };
  constexpr std::array<Sliders, 4> SETS = {{{true, 1000.f, 0.4f, 1.f}, {false, 400.f, 0.f, 0.f}, {false, 4000.f, 1.f, 1.f}, {false, 1000.f, 0.4f, 0.f}}};
  static const std::vector<Float4> SCENE = [] {
    auto scene = Scene(PatternColumns(), -12.f, 0.5f, 1.f);
    constexpr float INFINITY_VALUE = std::numeric_limits<float>::infinity();
    constexpr float NAN_VALUE = std::numeric_limits<float>::quiet_NaN();
    const std::array<Float4, 8> edges = {{{INFINITY_VALUE, 1.f, 0.f, 1.f}, {INFINITY_VALUE, INFINITY_VALUE, INFINITY_VALUE, 1.f}, {-INFINITY_VALUE, 1.f, 1.f, 1.f},
                                         {NAN_VALUE, 0.5f, 0.5f, 1.f}, {NAN_VALUE, NAN_VALUE, NAN_VALUE, 1.f},
                                         {65504.f, 65504.f, 65504.f, 1.f}, {-0.5f, -0.2f, -0.1f, 1.f}, {0.5f, 0.5f, 0.5f, NAN_VALUE}}};
    std::ranges::copy(edges, scene.end() - edges.size());
    return scene;
  }();
  // hdr_to_screen's alpha is frame generation's (0, no HUD yet): its colours alone.
  const auto count_different = [channels = (tone_mapper ? 4 : 3)](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    int different = 0;
    for (size_t i = 0; i < a.size(); ++i) {
      for (int c = 0; c < channels; ++c) {
        if (std::bit_cast<uint32_t>(a[i][c]) == std::bit_cast<uint32_t>(b[i][c]) || (std::isnan(a[i][c]) && std::isnan(b[i][c]))) continue;
        ++different;
        break;
      }
    }
    return different;
  };
  OffResult result;
  for (const float mode : {0.f, 1.f, 2.f, 3.f}) {
    for (const float encoding : {0.f, 1.f, 2.f}) {
      for (const Sliders& set : SETS) {
        Bindings bindings = (tone_mapper ? AttilaToneMapper(SCENE, set.identity_grade, 0.002f, 1.6f) : AttilaHdrToScreen(SCENE, set.identity_grade));
        auto si = AttilaInjection(mode, encoding);
        si.peak_white_nits = set.peak;
        si.hue_clip = set.hue_clip;
        si.gamma_correction = set.gamma_correction;
        bindings.injection = Bytes(si);
        const auto old_picture = Draw(before, bindings);
        result.different += count_different(Draw(shader, bindings), old_picture);
        si.game_mid_tones = 1.f;
        bindings.injection = Bytes(si);
        const int moved = count_different(Draw(shader, bindings), old_picture);
        if (mode == 0.f) {
          result.different += moved;
        } else {
          result.changed_by_row += moved;
        }
        ++result.draws;
      }
    }
  }
  return result;
}

struct Curve {
  const char* name;
  float low;
  float high;
};
constexpr std::array<Curve, 3> CURVES = {{{"0.33 / 0.66", 0.33f, 0.66f}, {"0.2 / 1.0", 0.2f, 1.f}, {"0.8 / 0.8", 0.8f, 0.8f}}};
constexpr std::array<float, 2> CONTRASTS = {1.f, 1.24f};

// The chart: rows 0 - 15 grey from 0 to 0.5, 16 - 23 grey 0.66, the rest colours to 0.18 (every hue, ten saturations).
constexpr size_t GREYS = size_t{WIDTH} * 16;
constexpr size_t LIMITS = size_t{WIDTH} * 24;

std::vector<Float4> MidTones() {
  std::vector<Float4> scene(PIXELS);
  for (size_t i = 0; i < PIXELS; ++i) {
    if (i < GREYS) {
      const float grey = 0.5f * static_cast<float>(i) / static_cast<float>(GREYS - 1);
      scene[i] = {grey, grey, grey, 1.f};
    } else if (i < LIMITS) {
      scene[i] = {0.66f, 0.66f, 0.66f, 1.f};
    } else {
      const size_t colour = i - LIMITS;
      const Float3 hue = Hue(360.f * static_cast<float>(colour % WIDTH) / WIDTH, static_cast<float>(colour / WIDTH % 10) / 10.f);
      const float scale = 0.18f * static_cast<float>(1 + (colour / WIDTH / 10)) / 3.f / std::max({hue[0], hue[1], hue[2]});
      scene[i] = {hue[0] * scale, hue[1] * scale, hue[2] * scale, 1.f};
    }
  }
  return scene;
}

// From 4 times white to 100: column 0 to 15 grey (the sun), the rest fire (hue 10 to 50 degrees, saturation 0.5 to 0.95).
std::vector<Float4> SunAndFire() {
  std::vector<Float4> scene(PIXELS);
  for (size_t i = 0; i < PIXELS; ++i) {
    const size_t column = i % WIDTH;
    const float brightness = 4.f * std::pow(25.f, static_cast<float>(i / WIDTH) / static_cast<float>(HEIGHT - 1));
    const Float3 hue = (column < 16 ? Float3{1.f, 1.f, 1.f}
                                    : Hue(10.f + (40.f * static_cast<float>(column % 8) / 7.f), 0.5f + (0.45f * static_cast<float>((column - 16) / 8) / 5.f)));
    scene[i] = {hue[0] * brightness, hue[1] * brightness, hue[2] * brightness, 1.f};
  }
  return scene;
}

// M6's: rows 0 to 3 the greys of WHITES; below them each row a ramp from 0.5 to 4, rows 4 to 7 grey, the rest fire (SunAndFire's
// hues, five saturations).
constexpr std::array<float, 4> WHITES = {0.8f, 1.f, 1.5f, 2.f};

std::vector<Float4> WhiteAndRamps() {
  std::vector<Float4> scene(PIXELS);
  for (size_t i = 0; i < PIXELS; ++i) {
    const size_t row = i / WIDTH;
    const float brightness = (row < WHITES.size() ? WHITES[row] : 0.5f * std::pow(8.f, static_cast<float>(i % WIDTH) / static_cast<float>(WIDTH - 1)));
    const Float3 hue = (row < 8 ? Float3{1.f, 1.f, 1.f}
                                 : Hue(10.f + (40.f * static_cast<float>(row % 8) / 7.f), 0.5f + (0.45f * static_cast<float>((row / 8) - 1) / 4.f)));
    scene[i] = {hue[0] * brightness, hue[1] * brightness, hue[2] * brightness, 1.f};
  }
  return scene;
}

struct Shaders {
  std::shared_future<Shader> tone_mapper;
  std::shared_future<Shader> hdr_to_screen;
  std::shared_future<Shader> matrix_alone;  // PsychoV35 taken out
};

Shaders CompileChain(const std::filesystem::path& root, const Fault* fault = nullptr) {
  return {.tone_mapper = CompileLater(root, TONE_MAPPER, fault),
          .hdr_to_screen = CompileLater(root, HDR_TO_SCREEN, fault),
          .matrix_alone = CompileLater(root, HDR_TO_SCREEN, fault,
                                       "#include \"./shared.h\"\n#include \"./psycho35.hlsli\"\n#define ApplyPsychoV35(color, peak, sdr) (color)\n")};
}

std::vector<uint8_t> Settings(float mode, float row) {
  auto si = AttilaInjection(mode, 1.f);
  si.gamma_correction = 0.f;
  si.hue_clip = 0.f;
  si.game_mid_tones = row;
  return Bytes(si);
}

float GameCurve(const Curve& curve, float x) {
  return (3.f * (1.f - x) * (1.f - x) * x * curve.low) + (3.f * (1.f - x) * x * x * curve.high) + (x * x * x);
}

std::vector<Float4> ToneMap(const Shader& shader, const std::vector<Float4>& pixels, const Curve& curve, float mode, float row) {
  std::vector<Float4> texels(256);
  for (int i = 0; i < 256; ++i) {
    const float x = (static_cast<float>(i) + 0.5f) / 256.f;
    const float s = GameCurve(curve, x);
    texels[i] = {s, s, s, 1.f};
  }
  Bindings bindings = AttilaToneMapper(pixels, true);
  bindings.views["g_scurve_texture_sampler"] = Texture2D(256, 1, texels);
  bindings.injection = Settings(mode, row);
  return Draw(shader, bindings);
}

// Linear, Paper White 1: the frame's gamma is 2.0 (Gamma Correction off) in both modes.
std::vector<Float3> ToScreen(const Shader& shader, const std::vector<Float4>& pixels, float contrast, float mode, float row) {
  Bindings bindings = AttilaHdrToScreen(pixels, true);
  const float offset = 0.5f * (1.f - contrast);
  // One register for each output (the shader's dot products), the offset in its w.
  bindings.words["colour_matrix"] = F({contrast, 0, 0, offset, 0, contrast, 0, offset, 0, 0, contrast, offset, 0, 0, 0, 1});
  bindings.injection = Settings(mode, row);
  const auto frame = Draw(shader, bindings);
  std::vector<Float3> linear(frame.size());
  std::ranges::transform(frame, linear.begin(), [](const Float4& o) {
    return Float3{std::max(o[0], 0.f) * o[0], std::max(o[1], 0.f) * o[1], std::max(o[2], 0.f) * o[2]};
  });
  return linear;
}

// The largest relative error of `ours` from `game` where `counts` and the game's channel is not clipped.
template <typename Counts>
double Worst(const std::vector<Float3>& ours, const std::vector<Float3>& game, size_t* judged, Counts counts) {
  double worst = 0.0;
  for (size_t i = 0; i < game.size(); ++i) {
    if (!counts(i) || std::ranges::any_of(game[i], [](float c) { return c < 0.002f || c > 0.999f; })) continue;
    ++*judged;
    for (int c = 0; c < 3; ++c) {
      worst = std::max(worst, std::abs((static_cast<double>(ours[i][c]) / game[i][c]) - 1.0));
    }
  }
  return worst;
}

// M1 to M6 with the row at `row` (M5 against `before`, the code before the row): each bar's failures. `judge`: every line printed and counted as the test's own; else only the
// sums are wanted (the row off, a planted fault).
std::map<std::string, int> Bars(const Shaders& shaders, const Shaders& before, float row, bool judge) {
  std::map<std::string, int> failed;
  const auto bar = [&](const char* name, bool passed, const std::string& line) {
    failed[name] += (passed ? 0 : 1);
    if (judge) {
      Judge(passed, std::string(name) + " " + line);
    }
  };
  const std::vector<Float4> scene = MidTones();
  auto brighter = scene;
  for (Float4& pixel : brighter) {
    for (int c = 0; c < 3; ++c) pixel[c] *= 1.02f;
  }
  const auto first_three = [](const std::vector<Float4>& frame) {
    std::vector<Float3> colours(frame.size());
    std::ranges::transform(frame, colours.begin(), [](const Float4& o) { return Float3{o[0], o[1], o[2]}; });
    return colours;
  };
  const auto greys = [](size_t i) { return i < GREYS; };
  const auto judge_greys = [&](const char* name, const std::string& what, const std::vector<Float3>& ours, const std::vector<Float3>& control,
                               const std::vector<Float3>& game) {
    size_t judged = 0;
    const double low = Worst(ours, game, &judged, greys);
    bar(name, judged > GREYS / 2 && low <= 0.002, std::format("{}: grey to 0.5: worst {:.3f} % over {} pixels (0.2)", what, 100.0 * low, judged));
    judged = 0;
    const double high = Worst(ours, game, &judged, [](size_t i) { return i >= GREYS && i < LIMITS; });
    bar(name, judged == LIMITS - GREYS && high <= 0.025, std::format("{}: grey 0.66: {:.3f} % over {} pixels (2.5)", what, 100.0 * high, judged));
    if (judge) {
      bar("M4", Worst(control, game, &judged, greys) > 0.002, std::format("{} {}: a scene 2 % brighter fails it", name, what));
    }
  };
  for (const Curve& curve : CURVES) {
    judge_greys("M1", std::format("S-curve {}", curve.name), first_three(ToneMap(shaders.tone_mapper.get(), scene, curve, 3.f, row)),
                (judge ? first_three(ToneMap(shaders.tone_mapper.get(), brighter, curve, 3.f, row)) : std::vector<Float3>{}), first_three(ToneMap(shaders.tone_mapper.get(), scene, curve, 0.f, row)));
  }
  for (const float contrast : CONTRASTS) {
    judge_greys("M2", std::format("contrast {}", contrast), ToScreen(shaders.matrix_alone.get(), scene, contrast, 3.f, row),
                (judge ? ToScreen(shaders.matrix_alone.get(), brighter, contrast, 3.f, row) : std::vector<Float3>{}), ToScreen(shaders.hdr_to_screen.get(), scene, contrast, 0.f, row));
  }
  const std::vector<Float4> white = WhiteAndRamps();
  // `grade`: the game's step on the copy's grey.
  const auto judge_white = [&](const std::string& what, const std::vector<Float3>& ours, auto grade) {
    double worst = 0.0;
    for (size_t i = 0; i < WHITES.size() * WIDTH; ++i) {
      // CInfinityRollOff (c_infinity_rolloff.hlsl): peak 1, start 0.5, strength 1.5.
      const float grey = white[i][0];
      const float inverse_position = 0.5f / (1.5f * (grey - 0.5f));
      const float copy = 0.5f + (0.5f / ((1.5f * inverse_position) + std::exp2(-inverse_position)));
      const double expected = static_cast<double>(grade(copy)) * grey / copy;
      for (int c = 0; c < 3; ++c) {
        worst = std::max(worst, std::abs((ours[i][c] / expected) - 1.0));
      }
    }
    bar("M6", worst <= 0.01, std::format("{}: grey 0.8 to 2 against the formula: worst {:.3f} % (1)", what, 100.0 * worst));
    double fall = 0.0;
    for (size_t row = WHITES.size(); row < HEIGHT; ++row) {
      double brightest = 0.0;
      for (size_t column = 0; column < WIDTH; ++column) {
        const double luminance = Luminance(ours[(row * WIDTH) + column]);
        brightest = std::max(brightest, luminance);
        fall = std::max(fall, 1.0 - (luminance / brightest));
      }
    }
    bar("M6", fall <= 0.001, std::format("{}: ramps from 0.5 to 4: deepest fall {:.3f} % (0.1)", what, 100.0 * fall));
  };
  for (const Curve& curve : CURVES) {
    judge_white(std::format("S-curve {}", curve.name), first_three(ToneMap(shaders.tone_mapper.get(), white, curve, 3.f, row)),
                [&](float x) { return GameCurve(curve, x); });
  }
  for (const float contrast : CONTRASTS) {
    judge_white(std::format("contrast {}", contrast), ToScreen(shaders.matrix_alone.get(), white, contrast, 3.f, row), [&](float x) {
      const float gamma = (contrast * std::sqrt(x)) + (0.5f * (1.f - contrast));
      return gamma * gamma;
    });
  }
  const std::vector<Float4> bright = SunAndFire();
  for (const Curve& curve : CURVES) {
    const auto game_graded = ToneMap(shaders.tone_mapper.get(), scene, curve, 0.f, row);
    const auto graded = ToneMap(shaders.tone_mapper.get(), scene, curve, 3.f, row);
    const auto bright_graded = ToneMap(shaders.tone_mapper.get(), bright, curve, 3.f, row);
    const auto bright_before = ToneMap(before.tone_mapper.get(), bright, curve, 3.f, 0.f);
    for (const float contrast : CONTRASTS) {
      size_t judged = 0;
      const double worst = Worst(ToScreen(shaders.hdr_to_screen.get(), graded, contrast, 3.f, row),
                                 ToScreen(shaders.hdr_to_screen.get(), game_graded, contrast, 0.f, row), &judged, [&](size_t i) {
                                   return std::max({scene[i][0], scene[i][1], scene[i][2], game_graded[i][0], game_graded[i][1], game_graded[i][2]}) <= 0.18f;
                                 });
      bar("M3", judged > 100 && worst <= 0.002, std::format("S-curve {}, contrast {}: every channel to 0.18: worst {:.3f} % over {} pixels (0.2)",
                                                            curve.name, contrast, 100.0 * worst, judged));
      const auto on = ToScreen(shaders.hdr_to_screen.get(), bright_graded, contrast, 3.f, row);
      const auto off = ToScreen(before.hdr_to_screen.get(), bright_before, contrast, 3.f, 0.f);
      double darker = 0.0;
      double lighter = 0.0;
      for (size_t i = 0; i < PIXELS; ++i) {
        const double change = (static_cast<double>(Luminance(on[i])) / Luminance(off[i])) - 1.0;
        darker = std::min(darker, change);
        lighter = std::max(lighter, change);
      }
      bar("M5", darker >= -0.015 && lighter <= 0.015, std::format("S-curve {}, contrast {}: sun and fire from 4 times white: {:+.3f} to {:+.3f} % (1.5)",
                                                                  curve.name, contrast, 100.0 * darker, 100.0 * lighter));
    }
  }
  return failed;
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 3);
  const std::filesystem::path root = argv[1];
  const std::filesystem::path before = argv[2];
  CreateDevice();

  const Shaders shipped = CompileChain(root);
  const Shaders old = CompileChain(before);
  struct Pass {
    const char* file;
    bool tone_mapper;
    std::shared_future<Shader> shipped;
    std::shared_future<Shader> before;
  };
  std::vector<Pass> passes;
  const auto add_pass = [&](const char* file, bool tone_mapper) {
    passes.push_back({.file = file, .tone_mapper = tone_mapper, .shipped = CompileLater(root, file), .before = CompileLater(before, file)});
  };
  for (const char* file : TONE_MAPPERS) {
    add_pass(file, true);
  }
  for (const char* file : LAST_PASSES) {
    add_pass(file, false);
  }
  const std::array<Fault, 8> faults = {{
      {.name = "the S-curve does not read the row", .file = "tone_mapper.hlsli", .from = "SI.game_mid_tones > 0.f", .to = "false", .bar = "M1"},
      {.name = "the colour matrix does not read the row", .file = "hdr_to_screen.hlsli", .from = "SI.game_mid_tones > 0.f", .to = "false", .bar = "M2"},
      {.name = "the roll-off starts at 0.18", .file = "shared.h", .from = "ComputeMaxChannelScale((color), 1.f, 0.5f)", .to = "ComputeMaxChannelScale((color), 1.f, 0.18f)", .bar = "M1"},
      {.name = "the roll-off starts at 0.66", .file = "shared.h", .from = "ComputeMaxChannelScale((color), 1.f, 0.5f)", .to = "ComputeMaxChannelScale((color), 1.f, 0.66f)", .bar = "M6"},
      {.name = "a hard clip at white", .file = "shared.h", .from = "renodx::tonemap::c_infinity_rolloff::ComputeMaxChannelScale((color), 1.f, 0.5f)", .to = "rcp(max(1.f, renodx::math::Max(abs(color))))", .bar = "M6"},
      {.name = "the S-curve's HDR range not given back", .file = "tone_mapper.hlsli", .from = "renodx::math::DivideSafe(graded_hdr, lut_scale.xxx, graded_hdr)", .to = "graded_hdr", .bar = "M5"},
      {.name = "t00 rolls off with the row off", .file = "tone_mapper.hlsli", .from = "SI.game_mid_tones > 0.f", .to = "SI.game_mid_tones >= 0.f", .bar = "M0"},
      {.name = "t01 rolls off with the row off", .file = "hdr_to_screen.hlsli", .from = "SI.game_mid_tones > 0.f", .to = "SI.game_mid_tones >= 0.f", .bar = "M0"},
  }};
  std::vector<Shaders> faulty;
  for (const Fault& fault : faults) {
    faulty.push_back(CompileChain(root, &fault));
  }

  for (const Pass& pass : passes) {
    const OffResult result = CompareOff(pass.tone_mapper, pass.shipped.get(), pass.before.get());
    Judge(result.draws == 48 && result.different == 0, std::format("M0 {}: row off (and Rendering Mode SDR with it on) in {} settings: {} pixels different (0)",
                                                                  pass.file, result.draws, result.different));
    Judge(result.changed_by_row > 0, std::format("M0 {}: the row changes {} pixels in the HDR modes", pass.file, result.changed_by_row));
  }
  Bars(shipped, old, 1.f, true);

  const auto must_fail = [](const std::string& name, const std::map<std::string, int>& failed, std::initializer_list<const char*> bars) {
    for (const char* bar : bars) {
      Judge(failed.at(bar) > 0, std::format("{}: {} of {}'s lines fail (at least 1)", name, failed.at(bar), bar));
    }
  };
  must_fail("The row off", Bars(shipped, old, 0.f, false), {"M1", "M2", "M3"});

  for (size_t i = 0; i < faults.size(); ++i) {
    const Fault& fault = faults[i];
    const std::string name = std::string("Planted fault, ") + fault.name;
    if (std::string(fault.bar) == "M0") {
      const bool tone_mapper = (std::string(fault.file) == "tone_mapper.hlsli");
      const int different = CompareOff(tone_mapper, (tone_mapper ? faulty[i].tone_mapper : faulty[i].hdr_to_screen).get(),
                                       (tone_mapper ? old.tone_mapper : old.hdr_to_screen).get())
                                .different;
      Judge(different > 0, std::format("{}: M0 sees {} pixels (at least 1)", name, different));
    } else {
      must_fail(name, Bars(faulty[i], old, 1.f, false), {fault.bar});
    }
  }
  std::printf(failures == 0 ? "MID TONES PASS\n" : "MID TONES: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
