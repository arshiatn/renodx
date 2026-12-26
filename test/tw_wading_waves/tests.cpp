// Waves Around Wading Units (wading_waves.hpp, wading_waves*.hlsl, water_effects.hpp PatchWaterWaves) on the graphics card, with the game's own
// water shaders as its device gets them, every patch of the add-on in them and the drawn surface's targets bound (made_waters.hpp, its bar M0).
// Bars, written before any number:
// T0 the drawing is the recorded river: the unpatched drawing's normal against the recorded one inside the water, correlation of x and of z >= .98.
// T1 RTX Remix's step: her lines as C++ (double and float) beside ours, 32 pushes, 300 steps, the window moved by 0, 1 and 700 cells, places below
//    0: heights within 1e-6 m, the shown slopes within 2e-4 (16-bit floats).
// T2 no seam: a push on the wrap line (world cell 0) against the same push 500 cells away: the same picture, shifted, within 1e-6 m.
// T2b the waves fade out before the window ends (wiring row 22): every cell's weight within 1e-3 of 1 - smoothstep(.30, .44 of the side) of the larger
//    of its two ways from the eye: 1 at .30, .5 at .37, 0 at .44. Both sizes.
// T3 the game's bits: five shaders, patched, nothing bound / a picture of zeros / weight 0: >= 99.9 % of the pixels have in all four targets the
//    bits of one of two drawings of the game's shader. The waves are patched in as water_builds.hpp's builds are: before the drawn surface's targets.
//    T3b with waves too: its face and depths (targets 5 and 7) written, with those bits.
// T4 the waves are where they are: a sine of known slopes, the normal within .0045 of normalize(n + w (W - up)), >= 99.9 % of the pixels, five shaders.
// T5 far pixels: eye 4 m up, 60 and 92 m away, waves of .6 m: error against the mean over the drawn pixel at most a third of level 0's.
// T6 time: the same walk at 30, 60 and 120 frames a second: mean steepness within 3 %; time stopped: the same bits.
// T7 who pushes, a made list: a man of 4 meshes, one of 11, one who stands, one who only turns, one without a past, one on a bridge, one 3 m under,
//    a NaN, an infinite one, one set down 100 m away, a rider over his horse, one on x = 0, an old record behind a block's last: the man of 4, the
//    man of 11, the horse and the one on x = 0 push once each; the push picture within 1e-6 of the same sum on the processor.
// T9 the eye 105 m on and 3 m up since the map was drawn: the same four, the same picture round the new window.
// Planted faults, each must turn its test red: F4 one who stands pushes (T7) | F6 every mesh pushes (T7) | F7 the map taken for this frame's (T9) | F1 the dent's rim left out (T1) | F2 the push not scaled by the way walked (T6) | F3 last frame's window
// handed over as this frame's (T1) | F5 the push picture laid like the wrapped state (T2) | F8 level 0 only (T5) | F11 slopes x and z changed over (T4;
// F11b in the step: T1) | F14 the waves' build without the drawn surface's targets (T3b) | F12b the fade ends at half the side (T2b) | F13 the water's time .1 s off (T0).
// Then the pictures: 160 made men and 12 horses wade through the recorded river for 6 s, drawn by the game's plane shader (pictures.py).
// tests.exe <src\games\twattila> <the game's .cso folder> <river_normal.dds> <the recorded river's folder> <out>
#include "test/tw_particle_history/mock_reshade.hpp"  // first: scene.hpp has a `device` of its own, the mock means ReShade's

#include <limits>
#include <span>

#include "../tw_water_light/scene.hpp"

#include "../tw_water_light/made_waters.hpp"

#include "src/games/twattila/wading_waves.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Wading waves test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {

namespace wading = twattila::wading_waves;
constexpr std::array<uint32_t, 5> RIVERS = {0x2E9F5935, 0x52228234, 0x5CB9A865, 0xC9FBACCB, 0x2E69BF8E};
constexpr float SPEED_OF_MEN = 1.4f;

fs::path source_folder;

// A push as Remix's caller hands it over: the place in cells of the world, wavePush.
struct Disturbance {
  std::array<double, 2> place;
  float push;
};

struct Pushes {
  ComPtr<ID3D11Buffer> places, arguments;
  ComPtr<ID3D11ShaderResourceView> view;

  Pushes() {
    const D3D11_BUFFER_DESC places_desc = {.ByteWidth = 256 * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                           .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
    const D3D11_BUFFER_DESC arguments_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS};
    Must(device->CreateBuffer(&places_desc, nullptr, places.GetAddressOf()), "places");
    Must(device->CreateBuffer(&arguments_desc, nullptr, arguments.GetAddressOf()), "arguments");
    Must(device->CreateShaderResourceView(places.Get(), nullptr, view.GetAddressOf()), "a view of the places");
  }
};

wading::Field MakeField(const wading::Size& size) {
  wading::Field field;
  if (!field.Make(device.Get(), size)) {
    std::printf("FAIL setup: the field\n");
    std::exit(1);
  }
  field.Rest(context.Get());
  return field;
}

// One frame of `field` with these pushes.
void Frame(wading::Field* field, const Pushes& pushes, double x, double z, float seconds, const std::vector<Disturbance>& disturbances) {
  const auto origin = field->OriginAt(x, z);
  std::vector<std::array<float, 4>> places(256);
  for (size_t index = 0; index < disturbances.size(); ++index) {
    const auto& [place, push] = disturbances[index];
    places[index] = {static_cast<float>(place[0] - origin[0]), static_cast<float>(place[1] - origin[1]), push, 0.f};
  }
  const std::array<UINT, 4> arguments = {6, static_cast<UINT>(disturbances.size()), 0, 0};
  context->ClearState();
  context->UpdateSubresource(pushes.places.Get(), 0, nullptr, places.data(), 0, 0);
  context->UpdateSubresource(pushes.arguments.Get(), 0, nullptr, arguments.data(), 0, 0);
  field->Advance(context.Get(), x, z, seconds, pushes.view.Get(), (disturbances.empty() ? nullptr : pushes.arguments.Get()));
}

// A shader of ours with `was` in its text (or its include's, which stands in for it) replaced.
ComPtr<ID3DBlob> Planted(const char* name, const char* target, const std::string& was, const std::string& now) {
  const fs::path path = source_folder / name;
  const auto text = Load<char>(path);
  std::string source(text.begin(), text.end());
  const size_t at = source.find(was);
  if (at == std::string::npos || source.find(was, at + 1) != std::string::npos) {
    std::printf("FAIL setup: '%s' does not stand once in %s\n", was.c_str(), name);
    std::exit(1);
  }
  source.replace(at, was.size(), now);
  return Compile(source, target, path.string().c_str());
}

// water_sim.comp.slang's lines on the processor, without spray, sludge and wind waves.
template <typename T>
struct Remix {
  int size;
  T cell_size;
  std::vector<std::array<T, 2>> state, next;
  std::vector<std::array<T, 2>> slopes;  // waterSimSlopes of the state before the last step

  Remix(const wading::Size& of) : size(static_cast<int>(of.cells)), cell_size(static_cast<T>(of.metres)), state(size_t{of.cells} * of.cells), next(state.size()), slopes(state.size()) {}

  // The places as Frame hands them to the card: 32-bit floats from the window's first cell.
  void Step(std::array<int, 2> origin, std::array<int, 2> old_origin, const std::vector<Disturbance>& disturbances) {
    const auto wrap = [&](int value) { return ((value % size) + size) % size; };
    const auto inside = [&](int x, int z, const std::array<int, 2>& window) { return x >= window[0] && z >= window[1] && x - window[0] < size && z - window[1] < size; };
    const auto height = [&](int x, int z) { return (inside(x, z, origin) && inside(x, z, old_origin)) ? state[(size_t(wrap(z)) * size) + wrap(x)][0] : T(0); };
    const auto smooth = [](T low, T high, T value) {
      const T t = std::clamp((value - low) / (high - low), T(0), T(1));
      return t * t * (T(3) - (T(2) * t));
    };
    const T per_step = T(1) / T(60) / cell_size;
    const T coefficient = std::min(per_step * per_step, T(0.3));
    const T keep = std::exp(T(-0.5) / T(60));
    for (int v = 0; v < size; ++v) {
      for (int u = 0; u < size; ++u) {
        const int x = origin[0] + wrap(u - origin[0]);
        const int z = origin[1] + wrap(v - origin[1]);
        const size_t at = (size_t(v) * size) + u;
        const std::array<T, 2> old = inside(x, z, old_origin) ? state[at] : std::array<T, 2>{};
        const T left = height(x - 1, z), right = height(x + 1, z), down = height(x, z - 1), up = height(x, z + 1);
        slopes[at] = {(right - left) * T(0.5) / cell_size, (up - down) * T(0.5) / cell_size};
        T velocity = (old[1] + (coefficient * (left + right + down + up - (T(4) * old[0])))) * keep;
        T level = (old[0] + velocity) * keep;
        const int edge = std::min({x - origin[0], z - origin[1], origin[0] + size - 1 - x, origin[1] + size - 1 - z});
        const T absorb = T(0.85) + (T(0.15) * smooth(T(0), T(size) / T(16), T(edge)));
        velocity *= absorb;
        level *= absorb;
        for (const auto& [place, push] : disturbances) {
          const double dx = x - origin[0] + 0.5 - static_cast<float>(place[0] - origin[0]);
          const double dz = z - origin[1] + 0.5 - static_cast<float>(place[1] - origin[1]);
          if (std::abs(dx) > 5. || std::abs(dz) > 5.) continue;
          const T squared = static_cast<T>(((dx * dx) + (dz * dz)) / (1.5 * 1.5));
          if (squared < T(9)) velocity -= static_cast<T>(push) * (std::exp(T(-2) * squared) - (T(0.25) * std::exp(T(-0.5) * squared)));
        }
        const T held = std::clamp(level, T(-0.08), T(0.08));
        if (held != level) velocity = T(0);
        next[at] = {held, velocity};
      }
    }
    std::swap(state, next);
  }
};

// T1's walk: `step` runs a frame with its eye and pushes.
template <typename Step>
void StepWalk(const wading::Size& size, const Step& step) {
  for (int frame = 0; frame < 300; ++frame) {
    // On by one cell at 60, by 700 at 120; the places round cell 0, a dozen of them pushed deep enough to meet the limit.
    const double eye_x = ((frame < 60 ? 0. : frame < 120 ? 1. : 701.) + 0.25) * size.metres;
    std::vector<Disturbance> pushes;
    if (frame % 9 == 0 && frame / 9 < 32) {
      const int index = frame / 9;
      pushes.push_back({.place = {(frame < 120 ? -40. : 420.) + (index * 7.31), 60. - (index * 5.17)}, .push = (index % 3 == 0 ? 0.03f : 0.0021f * static_cast<float>(1 + index))});
    }
    step(frame, eye_x, -3.2 * size.metres, pushes);
  }
}

void StepTests() {
  const wading::Size size = wading::SMALL_SIZE;
  const Pushes pushes;
  Remix<double> exact(size);
  Remix<float> single(size);
  std::array<int, 2> last = {};
  const wading::Field places = {.size = size};
  StepWalk(size, [&](int frame, double x, double z, const std::vector<Disturbance>& disturbances) {
    const auto origin = places.OriginAt(x, z);
    exact.Step(origin, (frame == 0 ? origin : last), disturbances);
    single.Step(origin, (frame == 0 ? origin : last), disturbances);
    last = origin;
  });
  const auto judge = [&](wading::Field field, bool forget_window) {
    StepWalk(size, [&](int, double x, double z, const std::vector<Disturbance>& disturbances) {
      if (forget_window) field.origin = field.OriginAt(x, z);
      Frame(&field, pushes, x, z, wading::STEP_SECONDS, disturbances);
    });
    const auto heights = Read<std::array<float, 2>>(field.state[field.latest].Get());
    const auto shown = Read<Half4>(field.shown.Get());
    double off_exact = 0., off_single = 0., off_slope = 0., highest = 0.;
    for (size_t at = 0; at < heights.size(); ++at) {
      off_exact = std::max(off_exact, std::abs(heights[at][0] - exact.state[at][0]));
      off_single = std::max(off_single, static_cast<double>(std::abs(heights[at][0] - single.state[at][0])));
      off_slope = std::max({off_slope, std::abs(Half(shown[at][0]) - exact.slopes[at][0]), std::abs(Half(shown[at][1]) - exact.slopes[at][1])});
      highest = std::max(highest, std::abs(exact.state[at][0]));
    }
    const auto text = std::format("heights off her lines in double by {:.2e} m, in float by {:.2e} m, slopes by {:.2e}; the highest wave {:.4f} m", off_exact, off_single, off_slope, highest);
    return std::pair{off_exact <= 1e-6 && off_single <= 1e-6 && off_slope <= 2e-4 && highest > 1e-3, text};
  };
  const auto [right, text] = judge(MakeField(size), false);
  Bar(right, "T1 " + text);
  const auto fault = [&](const char* name, wading::Field field, bool forget_window) {
    const auto [passed, said] = judge(std::move(field), forget_window);
    Bar(!passed, std::format("T1 planted fault {}, must be red: {}", name, said));
  };
  auto no_rim = MakeField(size);
  const auto rim = Planted("wading_waves_push.ps_5_0.hlsl", "ps_5_0", " - 0.25f * exp(-0.5f * distance_squared)", "");
  Must(device->CreatePixelShader(rim->GetBufferPointer(), rim->GetBufferSize(), nullptr, no_rim.push.ReleaseAndGetAddressOf()), "F1");
  fault("F1 the dent's rim left out", no_rim, false);
  fault("F3 last frame's window handed over as this frame's", MakeField(size), true);
  auto turned = MakeField(size);
  const auto changed = Planted("wading_waves_step.cs_5_0.hlsl", "cs_5_0", "float2(right - left, up - down)", "float2(up - down, right - left)");
  Must(device->CreateComputeShader(changed->GetBufferPointer(), changed->GetBufferSize(), nullptr, turned.step.ReleaseAndGetAddressOf()), "F11b");
  fault("F11b slopes x and z changed over in the step", turned, false);
}

void SeamTests() {
  const Pushes pushes;
  const int size = static_cast<int>(wading::WHOLE_SIZE.cells);
  const auto judge = [&](const wading::Field& made) {
    std::array<std::vector<std::array<float, 2>>, 2> heights;
    wading::Field field = made;
    for (int side = 0; side < 2; ++side) {
      field.Rest(context.Get());
      for (int frame = 0; frame < 90; ++frame) {
        Frame(&field, pushes, 0., 0., wading::STEP_SECONDS, (frame == 0 ? std::vector<Disturbance>{{.place = {(side * 500.) + 0.25, 0.25}, .push = 0.03f}} : std::vector<Disturbance>{}));
      }
      heights[side] = Read<std::array<float, 2>>(field.state[field.latest].Get());
    }
    double off = 0., highest = 0.;
    for (int z = -200; z < 200; ++z) {
      for (int x = -200; x < 200; ++x) {
        const size_t row = size_t((z + size) % size) * size;
        const double here = heights[0][row + ((x + size) % size)][0];
        off = std::max(off, std::abs(here - heights[1][row + ((x + 500 + size) % size)][0]));
        highest = std::max(highest, std::abs(here));
      }
    }
    return std::pair{off <= 1e-6 && highest > 1e-3, std::format("a push on the wrap line and one 500 cells on: {:.2e} m apart, the highest wave {:.4f} m", off, highest)};
  };
  const auto [right, text] = judge(MakeField(wading::WHOLE_SIZE));
  Bar(right, "T2 " + text);
  auto wrapped = MakeField(wading::WHOLE_SIZE);
  const auto laid = Planted("wading_waves_step.cs_5_0.hlsl", "cs_5_0", "pushes.Load(int3(cell - origin, 0))", "pushes.Load(int3(texel, 0))");
  Must(device->CreateComputeShader(laid->GetBufferPointer(), laid->GetBufferSize(), nullptr, wrapped.step.ReleaseAndGetAddressOf()), "F5");
  const auto [passed, said] = judge(wrapped);
  Bar(!passed, "T2 planted fault F5 the push picture laid like the wrapped state, must be red: " + said);
}

void FadeTests() {
  const Pushes pushes;
  const auto judge = [&](wading::Field field) {
    const double cells = field.size.cells;
    const std::array<double, 2> eye = {10.4, -700.8};  // in cells
    Frame(&field, pushes, eye[0] * field.size.metres, eye[1] * field.size.metres, wading::STEP_SECONDS, {});
    const auto shown = Read<Half4>(field.shown.Get());
    const auto origin = field.OriginAt(eye[0] * field.size.metres, eye[1] * field.size.metres);
    const auto wrap = [&](int value) { return static_cast<size_t>(((value % static_cast<int>(cells)) + static_cast<int>(cells)) % static_cast<int>(cells)); };
    double off = 0.;
    for (int z = origin[1]; z < origin[1] + static_cast<int>(cells); ++z) {
      for (int x = origin[0]; x < origin[0] + static_cast<int>(cells); ++x) {
        const double away = std::max(std::abs(x + 0.5 - eye[0]), std::abs(z + 0.5 - eye[1])) / cells;
        const double along = std::clamp((away - 0.30) / 0.14, 0., 1.);
        off = std::max(off, std::abs(Half(shown[(wrap(z) * static_cast<size_t>(cells)) + wrap(x)][2]) - (1. - (along * along * (3. - (2. * along))))));
      }
    }
    const auto weight = [&](double away) { return Half(shown[(wrap(-701) * static_cast<size_t>(cells)) + wrap(static_cast<int>(std::lround(eye[0] + (away * cells))))][2]); };
    return std::pair{off <= 1e-3, std::format("{} cells a side: the weight at most {:.5f} off; at .30, .37, .44 of the side {:.3f} {:.3f} {:.3f}", field.size.cells, off, weight(0.30), weight(0.37), weight(0.44))};
  };
  for (const auto& size : {wading::WHOLE_SIZE, wading::SMALL_SIZE}) {
    const auto [right, text] = judge(MakeField(size));
    Bar(right, "T2b " + text);
  }
  auto wide = MakeField(wading::WHOLE_SIZE);
  const auto late = Planted("wading_waves_step.cs_5_0.hlsl", "cs_5_0", "0.44f * size", "0.5f * size");
  Must(device->CreateComputeShader(late->GetBufferPointer(), late->GetBufferSize(), nullptr, wide.step.ReleaseAndGetAddressOf()), "F12b");
  const auto [passed, said] = judge(wide);
  Bar(!passed, "T2b planted fault F12b the fade ends at half the side, must be red: " + said);
}

// A shown picture of the test's own, slopes `slope` at a cell's middle in metres.
template <typename Slope>
wading::Field Laid(float weight, const Slope& slope) {
  auto field = MakeField(wading::WHOLE_SIZE);
  const UINT cells = field.size.cells;
  std::vector<std::array<float, 4>> texels(size_t{cells} * cells);
  for (UINT z = 0; z < cells; ++z) {
    for (UINT x = 0; x < cells; ++x) {
      const std::array<double, 2> at = slope((x + 0.5) * wading::WHOLE_SIZE.metres, (z + 0.5) * wading::WHOLE_SIZE.metres);
      texels[(size_t{z} * cells) + x] = {static_cast<float>(at[0]), static_cast<float>(at[1]), weight, 0.f};
    }
  }
  // Through a draw's worth of conversion: the card rounds to its 16-bit floats.
  const auto wide = ViewOf(Texture(cells, cells, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), cells * 16).Get());
  const auto copy = Compile("Texture2D<float4> from : register(t0); RWTexture2D<float4> to : register(u0);"
                            "[numthreads(16, 16, 1)] void main(uint2 id : SV_DispatchThreadID) { to[id] = from[id]; }", "cs_5_0");
  ComPtr<ID3D11ComputeShader> shader;
  Must(device->CreateComputeShader(copy->GetBufferPointer(), copy->GetBufferSize(), nullptr, shader.GetAddressOf()), "a copy");
  context->ClearState();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, wide.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, field.shown_writes.GetAddressOf(), nullptr);
  context->Dispatch(cells / 16, cells / 16, 1);
  context->ClearState();
  context->GenerateMips(field.shown.Get());
  return field;
}

ComPtr<ID3D11SamplerState> WaterSampler(bool level_0_only = false) {
  D3D11_SAMPLER_DESC desc = water::WaterSampler(0.f);
  if (level_0_only) {
    desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    desc.MaxLOD = 0.f;
  }
  ComPtr<ID3D11SamplerState> sampler;
  Must(device->CreateSamplerState(&desc, sampler.GetAddressOf()), "the water's sampler");
  return sampler;
}

ComPtr<ID3D11PixelShader> PixelShader(const std::vector<uint8_t>& code, const std::string& what) {
  ComPtr<ID3D11PixelShader> shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) Bar(false, what + ": not patched");
  return shader;
}

// The build `code` with the drawn surface's targets behind every other patch, as the game's own has them.
std::vector<uint8_t> WithSurface(const std::vector<uint8_t>& code, uint32_t hash) {
  return (code.empty() ? code : twattila::dxbc::AddSurfaceTargets(code, twattila::drawn_surface::Plant(hash), twattila::drawn_surface::FaceMark(hash)));
}

// One drawing of `hash`'s water by `pixel` with the waves' picture (null: none) bound.
void DrawWater(uint32_t hash, ID3D11PixelShader* pixel, ID3D11ShaderResourceView* waves, const ComPtr<ID3D11SamplerState>& sampler) {
  Bind(hash);
  constexpr std::array<FLOAT, 4> NONE = {-1.f, -1.f, -1.f, -1.f};
  for (const auto& target : scene.targets) context->ClearRenderTargetView(target.Get(), NONE.data());
  context->PSSetShader(pixel, nullptr, 0);
  context->PSSetShaderResources(water::WADING_WAVES_SLOT, 1, &waves);
  context->PSSetSamplers(water::WATER_SAMPLER_SLOT, 1, sampler.GetAddressOf());
  context->Draw(6, 0);
}

// Where the water is at the pixel's (`x`, `y`) place, from the eye, in metres; none above the horizon.
struct WaterPlaces {
  std::array<double, 16> inverse = *twattila::frame_history::Inverse(twattila::frame_history::RowsFromEye(scene.seen.view_projection, scene.seen.position));

  [[nodiscard]] std::optional<std::array<double, 2>> At(double x, double y) const {
    const std::array<double, 2> ndc = {(x / W * 2.) - 1., 1. - (y / H * 2.)};
    std::array<double, 3> ray;
    for (int axis = 0; axis < 3; ++axis) ray[axis] = (inverse[axis * 4] * ndc[0]) + (inverse[(axis * 4) + 1] * ndc[1]) + inverse[(axis * 4) + 3] + inverse[(axis * 4) + 2];
    if (ray[1] >= -1e-9) return std::nullopt;
    const double by = (SURFACE - scene.seen.position[1]) / ray[1];
    return std::array{(by * ray[0]) + scene.seen.position[0], (by * ray[2]) + scene.seen.position[2]};
  }
};

// normalize(n + weight x (W - up)) of a normal's x and z.
std::array<double, 3> Waved(double x, double z, const std::array<double, 2>& slope, double weight) {
  const double wave = 1. / std::sqrt(1. + (slope[0] * slope[0]) + (slope[1] * slope[1]));
  std::array<double, 3> n = {x - (weight * slope[0] * wave), std::sqrt(std::max(0., 1. - (x * x) - (z * z))) + (weight * (wave - 1.)), z - (weight * slope[1] * wave)};
  const double length = std::hypot(n[0], n[1], n[2]);
  for (double& axis : n) axis /= length;
  return n;
}

void ShaderTests(const fs::path& game_shaders) {
  const auto sampler = WaterSampler();
  constexpr double TURN = 2. * std::numbers::pi;
  const auto sine = [](double x, double z) {
    const double phase = std::cos(TURN * ((x * 100.) + (z * 60.)) / water::WADING_WINDOW);
    return std::array{0.15 * phase, 0.08 * phase};
  };
  const auto zeros = Laid(1.f, [](double, double) { return std::array{0., 0.}; });
  const auto unweighted = Laid(0.f, sine);
  const auto waves = Laid(0.7f, sine);
  const auto turned = Laid(0.7f, [&](double x, double z) { return std::array{sine(x, z)[1], sine(x, z)[0]}; });
  for (const uint32_t hash : RIVERS) {
    const auto& shader = *std::ranges::find(WATERS, hash, &water::WaterShader::hash);
    const auto waved_code = water::PatchWaterWaves(MadeWater(game_shaders, hash, SURFACE_STEP).code, shader);
    const auto waved = PixelShader(WithSurface(waved_code, hash), std::format("T3 {:08X}", hash));
    const auto no_surface = PixelShader(waved_code, std::format("F14 {:08X}", hash));
    // The maps are cut from the bytes the water's own patches get (OnCreateWater).
    const auto before_water = MadeWater(game_shaders, hash, WATER_STEP | SURFACE_STEP).code;
    const auto waved_map = PixelShader(water::PatchWaveMap(water::PatchWaterWaves(before_water, shader), shader), std::format("T4 {:08X}", hash));
    const auto game_map = PixelShader(water::PatchWaveMap(before_water, shader), std::format("T4 {:08X}, the game's", hash));
    if (!waved || !no_surface || !waved_map || !game_map) continue;

    LookFrom(EYE, {0.81, -0.36, -0.47}, SURFACE - 1.5);
    struct Drawing {
      std::array<std::vector<Half4>, 4> game;
      std::vector<uint32_t> faces;
      std::vector<std::array<uint32_t, 2>> depths;
    };
    const auto all_targets = [&](ID3D11PixelShader* pixel, ID3D11ShaderResourceView* picture) {
      context->ClearRenderTargetView(standing.targets[0].Get(), std::array<FLOAT, 4>{}.data());
      context->ClearRenderTargetView(standing.targets[2].Get(), std::array<FLOAT, 4>{-1.f, -1.f, -1.f, -1.f}.data());
      DrawWater(hash, pixel, picture, sampler);
      Drawing drawing;
      std::ranges::transform(scene.targets, drawing.game.begin(), [](const auto& target) { return Read<Half4>(target.Get()); });
      drawing.faces = Read<uint32_t>(standing.targets[0].Get());
      drawing.depths = Read<std::array<uint32_t, 2>>(standing.targets[2].Get());
      return drawing;
    };
    // The share of the drawn pixels whose face and depths are written, with the bits of one of the game's two drawings, in per cent.
    const auto surface_share = [](const Drawing& ours, const Drawing& once, const Drawing& again) {
      constexpr uint32_t CLEARED = std::bit_cast<uint32_t>(-1.f);
      size_t drawn = 0, same = 0;
      for (size_t at = 0; at < once.faces.size(); ++at) {
        if (once.game[3][at] == Half4{0xBC00, 0xBC00, 0xBC00, 0xBC00}) continue;
        ++drawn;
        const auto equals = [&](const Drawing& game) { return ours.faces[at] == game.faces[at] && ours.depths[at] == game.depths[at]; };
        same += (ours.faces[at] != 0 && ours.depths[at][0] != CLEARED && (equals(once) || equals(again))) ? 1 : 0;
      }
      return 100. * static_cast<double>(same) / static_cast<double>(std::max<size_t>(drawn, 1));
    };
    const auto once = all_targets(scene.pixels[hash].Get(), nullptr);
    const auto again = all_targets(scene.pixels[hash].Get(), nullptr);
    for (const auto& [name, picture] : {std::pair{"nothing bound", static_cast<ID3D11ShaderResourceView*>(nullptr)}, std::pair{"a picture of zeros", zeros.shown.Get()},
                                        std::pair{"weight 0", unweighted.shown.Get()}, std::pair{"waves, must differ", waves.shown.Get()}}) {
      const auto ours = all_targets(waved.Get(), picture);
      size_t drawn = 0, same = 0;
      for (size_t at = 0; at < once.game[3].size(); ++at) {
        if (once.game[3][at] == Half4{0xBC00, 0xBC00, 0xBC00, 0xBC00}) continue;
        ++drawn;
        const auto equals = [&](const auto& picture_of) { return std::ranges::all_of(std::array{0, 1, 2, 3}, [&](int target) { return ours.game[target][at] == picture_of.game[target][at]; }); };
        same += (equals(once) || equals(again)) ? 1 : 0;
      }
      const double share = 100. * static_cast<double>(same) / static_cast<double>(std::max<size_t>(drawn, 1));
      const bool differs = picture == waves.shown.Get();
      Bar(drawn > 1000000 && (differs ? share < 50. : share >= 99.9), std::format("T3 {:08X}, {}: {:.3f} % of {} pixels have the game's bits", hash, name, share, drawn));
      const double surface = surface_share(ours, once, again);
      Bar(surface >= 99.9, std::format("T3b {:08X}, {}: {:.3f} % have the drawn surface's face and depths", hash, name, surface));
    }
    const double left_out = surface_share(all_targets(no_surface.Get(), nullptr), once, again);
    Bar(left_out < 99.9, std::format("T3b {:08X} planted fault F14 the waves' build without the drawn surface's targets, must be red: {:.3f} %", hash, left_out));

    LookFrom({EYE[0], SURFACE + 20., EYE[2]}, {0.5, -0.8, 0.2}, SURFACE - 1.5);
    const WaterPlaces places;
    DrawWater(hash, game_map.Get(), nullptr, sampler);
    const auto still = Read<Half4>(scene.targets[0].Get());
    const auto judge = [&](ID3D11ShaderResourceView* picture) {
      DrawWater(hash, waved_map.Get(), picture, sampler);
      const auto drawn = Read<Half4>(scene.targets[0].Get());
      size_t judged = 0, right = 0;
      for (UINT y = 0; y < H; y += 3) {
        for (UINT x = 0; x < W; x += 3) {
          const size_t at = (size_t{y} * W) + x;
          const auto place = places.At(x + 0.5, y + 0.5);
          if (Half(still[at][3]) != 1.f || !place) continue;
          ++judged;
          const auto expected = Waved(Half(still[at][0]), Half(still[at][2]), sine((*place)[0], (*place)[1]), 0.7);
          right += (std::abs(Half(drawn[at][0]) - expected[0]) <= 0.0045 && std::abs(Half(drawn[at][2]) - expected[2]) <= 0.0045) ? 1 : 0;
        }
      }
      const double share = 100. * static_cast<double>(right) / static_cast<double>(std::max<size_t>(judged, 1));
      return std::pair{judged > 100000 && share >= 99.9, std::format("{:.3f} % of {} pixels have the wave's normal", share, judged)};
    };
    const auto [right, text] = judge(waves.shown.Get());
    Bar(right, std::format("T4 {:08X}: {}", hash, text));
    const auto [passed, said] = judge(turned.shown.Get());
    Bar(!passed, std::format("T4 {:08X} planted fault F11 slopes x and z changed over, must be red: {}", hash, said));
  }

  // T5: over still water, so the waves alone are judged.
  const auto game_waves = scene.waves;
  constexpr std::array<float, 4> STILL = {0.498039f, 0.498039f, 0.498039f, 0.498039f};
  scene.waves = ViewOf(Texture(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, STILL.data(), 16).Get());
  const auto short_slope = [](double x) { return 0.2 * std::cos(TURN * x / 0.6); };
  const auto short_waves = Laid(1.f, [&](double x, double) { return std::array{short_slope(x), 0.}; });
  const auto& plane = *std::ranges::find(WATERS, PLANE, &water::WaterShader::hash);
  const auto far_map = PixelShader(water::PatchWaveMap(water::PatchWaterWaves(MadeWater(game_shaders, PLANE, WATER_STEP | SURFACE_STEP).code, plane), plane), "T5");
  LookFrom({EYE[0], SURFACE + 4., EYE[2]}, {1., -0.055, 0.}, SURFACE - 1.5);
  const WaterPlaces places;
  std::array<double, 2> error = {};
  for (int arm = 0; arm < 2; ++arm) {
    DrawWater(PLANE, far_map.Get(), short_waves.shown.Get(), WaterSampler(arm == 1));
    const auto drawn = Read<Half4>(scene.targets[0].Get());
    double sum = 0.;
    size_t count = 0;
    for (const double away : {60., 92.}) {
      UINT row = H - 1;
      while (row > 0 && (!places.At(W / 2., row + 0.5) || (*places.At(W / 2., row + 0.5))[0] - EYE[0] < away)) --row;
      for (UINT y = row - 2; y <= row + 2; ++y) {
        for (UINT x = 0; x < W; x += 7) {
          double mean = 0.;
          for (int part = 0; part < 256; ++part) mean += Waved(0., 0., {short_slope((*places.At(x + 0.5, y + ((part + 0.5) / 256.)))[0]), 0.}, 1.)[0] / 256.;
          sum += std::pow(Half(drawn[(size_t{y} * W) + x][0]) - mean, 2.);
          ++count;
        }
      }
    }
    error[arm] = std::sqrt(sum / static_cast<double>(count));
  }
  scene.waves = game_waves;
  Bar(error[0] <= error[1] / 3., std::format("T5 60 and 92 m away: {:.4f} off the pixel's mean, level 0 alone {:.4f}", error[0], error[1]));
  Bar(error[1] > 0.02, std::format("T5 planted fault F8 level 0 only, must be red: {:.4f} off", error[1]));
}

void TimeTests() {
  const Pushes pushes;
  const wading::Size size = wading::WHOLE_SIZE;
  const auto steepness = [&](int rate, bool scaled) {
    auto field = MakeField(size);
    for (int frame = 1; frame <= rate * 6; ++frame) {
      const double x = SPEED_OF_MEN * static_cast<double>(frame) / rate;
      const float way = SPEED_OF_MEN / static_cast<float>(scaled ? rate : 60);
      Frame(&field, pushes, 0., 0., 1.f / static_cast<float>(rate), {{.place = {x / size.metres, 3. / size.metres}, .push = wading::PushOf(way, size)}});
    }
    const auto before = Read<Half4>(field.shown.Get());
    Frame(&field, pushes, 0., 0., 0.f, {});
    const bool stands = before == Read<Half4>(field.shown.Get());
    double sum = 0.;
    for (const auto& texel : before) sum += std::hypot(Half(texel[0]), Half(texel[1]));
    return std::pair{sum / static_cast<double>(before.size()), stands};
  };
  for (const bool scaled : {true, false}) {
    std::array<double, 3> mean;
    bool stands = true;
    for (int index = 0; index < 3; ++index) {
      const auto [value, still] = steepness(30 << index, scaled);
      mean[index] = value;
      stands = stands && still;
    }
    const bool right = mean[1] > 0. && std::abs((mean[0] / mean[1]) - 1.) <= 0.03 && std::abs((mean[2] / mean[1]) - 1.) <= 0.03;
    const auto text = std::format("mean steepness at 30, 60, 120 frames a second: {:.3e} {:.3e} {:.3e}", mean[0], mean[1], mean[2]);
    if (scaled) {
      Bar(right, "T6 " + text);
      Bar(stands, "T6 time stopped: the same bits");
    } else {
      Bar(!right, "T6 planted fault F2 the push not scaled by the way walked, must be red: " + text);
    }
  }
}

struct Soldier {
  std::array<float, 3> place;
  std::array<float, 3> velocity;
  uint32_t flags = 0x40000000u;  // soldier_past.hlsli SOLDIER_PLACED
  UINT meshes = 1;
};

// T7 and T9: `Find` with `soldiers`, each mesh in a block of its own, over a map of level water `water` high drawn from `map_eye`, seen from `eye`.
void PushersTests() {
  constexpr uint32_t PLACED = 0x40000000u, STOOD = 0x80000000u;
  constexpr float WATER = 1.f, BED = 0.5f, SECONDS = 1.f / 60.f;
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float infinite = std::numeric_limits<float>::infinity();
  const std::vector<Soldier> soldiers = {
      {.place = {10.f, BED, 5.f}, .velocity = {1.4f, 0.f, 0.f}, .meshes = 4},
      {.place = {10.6f, BED, 5.3f}, .velocity = {0.f, 0.f, 1.4f}, .meshes = 11},
      {.place = {14.f, BED, 5.f}, .velocity = {5.f, 0.f, 2.f}},                               // a horse
      {.place = {0.f, BED, -7.f}, .velocity = {-1.f, 0.f, 0.5f}},                             // on x = 0
      {.place = {14.f, BED + 1.f, 5.f}, .velocity = {5.f, 0.f, 2.f}},                         // its rider
      {.place = {20.f, BED, 5.f}, .velocity = {1.4f, 0.f, 0.f}, .flags = PLACED | STOOD},     // stands, the velocity he had
      {.place = {22.f, BED, 5.f}, .velocity = {0.f, 0.f, 0.f}},                               // turns
      {.place = {24.f, BED, 5.f}, .velocity = {1.4f, 0.f, 0.f}, .flags = 0},                  // no past
      {.place = {26.f, 4.f, 5.f}, .velocity = {1.4f, 0.f, 0.f}},                              // on a bridge
      {.place = {28.f, -2.f, 5.f}, .velocity = {1.4f, 0.f, 0.f}},                             // 3 m under
      {.place = {nan, BED, 5.f}, .velocity = {1.4f, 0.f, 0.f}},
      {.place = {30.f, BED, 5.f}, .velocity = {infinite, 0.f, 0.f}},
      {.place = {32.f, BED, 5.f}, .velocity = {100.f / SECONDS, 0.f, 0.f}},                   // set down 100 m away
  };
  constexpr size_t PUSH = 4;  // the first four
  constexpr UINT BLOCK = 64;
  std::vector<std::array<uint32_t, 4>> blocks, records, states;
  for (const auto& soldier : soldiers) {
    for (UINT mesh = 0; mesh < soldier.meshes; ++mesh) {
      blocks.push_back({mesh, 0, 0, 1});
      for (UINT at = 0; at < BLOCK; ++at) {
        // Behind the block's one record: old ones, each a man who walks.
        const Soldier drawn = (at == 0) ? soldier : Soldier{.place = {40.f + static_cast<float>(at), BED, static_cast<float>(blocks.size())}, .velocity = {1.4f, 0.f, 0.f}};
        for (size_t axis = 0; axis < 3; ++axis) records.push_back({0, 0, 0, std::bit_cast<uint32_t>(drawn.place[axis])});
        records.push_back({});
        states.push_back({std::bit_cast<uint32_t>(drawn.velocity[0]), std::bit_cast<uint32_t>(drawn.velocity[1]), std::bit_cast<uint32_t>(drawn.velocity[2]), drawn.flags});
        states.push_back({});
        states.push_back({});
      }
    }
  }
  const auto view = [](const std::vector<std::array<uint32_t, 4>>& texels) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(texels.size() * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data()};
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    view_desc.Buffer.NumElements = static_cast<UINT>(texels.size());
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> made;
    Must(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()), "a soldiers' buffer");
    Must(device->CreateShaderResourceView(buffer.Get(), &view_desc, made.GetAddressOf()), "a soldiers' view");
    return made;
  };
  const auto record_view = view(records), block_view = view(blocks), state_view = view(states);
  const wading::SoldierViews views = {.records = record_view.Get(), .blocks = block_view.Get(), .states = state_view.Get(), .block_count = static_cast<UINT>(blocks.size()),
                                      .time_step = SECONDS};
  constexpr double SIDE = twattila::water_effects::WADING_WINDOW;
  constexpr std::array<double, 3> MAP_EYE = {0., 171.6, 0.};
  const std::vector<float> depths(size_t{wading::MAP_TEXELS} * wading::MAP_TEXELS, static_cast<float>(((WATER - MAP_EYE[1]) / wading::MAP_HEIGHTS) + 0.5));
  const auto map_view = ViewOf(Texture(wading::MAP_TEXELS, wading::MAP_TEXELS, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depths.data(), wading::MAP_TEXELS * 4).Get());
  const auto map_from = [&](const std::array<double, 3>& eye) {
    return wading::HeightMap{.depths = map_view.Get(), .corner = {eye[0] - (SIDE / 2.), eye[2] - (SIDE / 2.)}, .side = SIDE, .eye_height = eye[1]};
  };

  // How many pushed, and the push picture's worst cell against the four's sum.
  const auto look = [&](const wading::Size& size, const std::array<double, 3>& eye, const wading::HeightMap& map, const ComPtr<ID3D11ComputeShader>& who) {
    auto field = MakeField(size);
    wading::Pushers pushers;
    if (!pushers.Make(device.Get())) {
      std::printf("FAIL setup: the pushers\n");
      std::exit(1);
    }
    if (who) pushers.who = who;
    const auto window = field.OriginAt(eye[0], eye[2]);
    context->ClearState();
    pushers.Find(context.Get(), size, window, map, views);
    field.Advance(context.Get(), eye[0], eye[2], SECONDS, pushers.places.Get(), pushers.arguments.Get());
    const auto picture = Read<float>(field.pushes.Get());
    const auto count = pushers.TakeCount(context.Get());  // Read waited for the card
    double worst = 0.;
    std::vector<double> sum(picture.size());
    for (const auto& soldier : std::span(soldiers).first(PUSH)) {
      const double x = (soldier.place[0] / double{size.metres}) - window[0];
      const double z = (soldier.place[2] / double{size.metres}) - window[1];
      const double push = wading::PushOf(std::hypot(soldier.velocity[0], soldier.velocity[2]) * SECONDS, size);
      for (int v = static_cast<int>(z) - 6; v <= static_cast<int>(z) + 6; ++v) {
        for (int u = static_cast<int>(x) - 6; u <= static_cast<int>(x) + 6; ++u) {
          const double away = (((u + 0.5 - x) * (u + 0.5 - x)) + ((v + 0.5 - z) * (v + 0.5 - z))) / (1.5 * 1.5);
          if (away < 9.) sum.at((size_t(v) * size.cells) + u) -= push * (std::exp(-2. * away) - (0.25 * std::exp(-0.5 * away)));
        }
      }
    }
    for (size_t cell = 0; cell < sum.size(); ++cell) worst = std::max(worst, std::abs(sum[cell] - picture[cell]));
    return std::pair{count == PUSH && worst <= 1e-6, std::format("{} push, the picture off by {:.2e} at most", count ? static_cast<int>(*count) : -1, worst)};
  };
  const auto planted = [](const std::string& was, const std::string& now) {
    const auto code = Planted("wading_waves_who.cs_5_0.hlsl", "cs_5_0", was, now);
    ComPtr<ID3D11ComputeShader> shader;
    Must(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()), "a planted fault");
    return shader;
  };
  constexpr std::array<double, 3> MOVED_EYE = {105., 174.6, 0.};
  for (const auto& size : {wading::WHOLE_SIZE, wading::SMALL_SIZE}) {
    const auto [right, text] = look(size, MAP_EYE, map_from(MAP_EYE), nullptr);
    Bar(right, std::format("T7 {} cells: {}", size.cells, text));
    const auto [moved, moved_text] = look(size, MOVED_EYE, map_from(MAP_EYE), nullptr);
    Bar(moved, std::format("T9 {} cells, the eye 105 m on: {}", size.cells, moved_text));
  }
  const auto [stood, stood_text] = look(wading::WHOLE_SIZE, MAP_EYE, map_from(MAP_EYE), planted("(state.w & (SOLDIER_PLACED | SOLDIER_STOOD)) != SOLDIER_PLACED", "(state.w & SOLDIER_PLACED) == 0u"));
  Bar(!stood, "T7 planted fault F4 one who stands pushes, must be red: " + stood_text);
  const auto [meshes, meshes_text] = look(wading::WHOLE_SIZE, MAP_EYE, map_from(MAP_EYE), planted("else if (first_of_place[cell] == id.x)", "else"));
  Bar(!meshes, "T7 planted fault F6 every mesh pushes, must be red: " + meshes_text);
  const auto [wrong_map, wrong_text] = look(wading::WHOLE_SIZE, MOVED_EYE, map_from(MOVED_EYE), nullptr);
  Bar(!wrong_map, "T9 planted fault F7 the map taken for this frame's, must be red: " + wrong_text);
}

void RiverTests(const fs::path& game_shaders, const fs::path& river) {
  const auto camera = Load<float>(river / "camera.bin");
  const auto level = Load<float>(river / "level.bin");
  const auto recorded = Load<uint32_t>(river / "water_normal.bin");
  const auto inside = Load<uint8_t>(river / "water.bin");
  auto day = Load<float>(river / "light.bin");
  day[45] = 0.f;  // g_ssr_enabled: the shader mirrors the sky itself
  std::array<float, 16> rows;
  std::copy_n(camera.begin() + 36, 16, rows.begin());
  scene.SetWater(camera[0], camera[2], level[0]);
  scene.lighting_constants = Constants(day.data(), day.size() * 4);
  scene.bed_depth = ViewOf(Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, Load<uint32_t>(river / "bed_depth.bin").data(), W * 4).Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  scene.refraction = ViewOf(Texture(W / 2, H / 2, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, Load<float>(river / "lit_bed.bin").data(), W / 2 * 16).Get());
  // The recorded sky: 6 faces of 9 levels, R11G11B10_FLOAT.
  const auto sky = Load<uint32_t>(river / "sky.bin");
  std::array<D3D11_SUBRESOURCE_DATA, 54> faces;
  size_t at_texel = 0;
  for (UINT index = 0; index < faces.size(); ++index) {
    const UINT side = 256u >> (index % 9);
    faces[index] = {.pSysMem = &sky[at_texel], .SysMemPitch = side * 4};
    at_texel += size_t{side} * side;
  }
  constexpr D3D11_TEXTURE2D_DESC SKY = {.Width = 256, .Height = 256, .MipLevels = 9, .ArraySize = 6, .Format = DXGI_FORMAT_R11G11B10_FLOAT, .SampleDesc = {.Count = 1},
                                        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  ComPtr<ID3D11Texture2D> cube;
  Must(device->CreateTexture2D(&SKY, faces.data(), cube.GetAddressOf()), "the sky");
  Must(device->CreateShaderResourceView(cube.Get(), nullptr, scene.cube.ReleaseAndGetAddressOf()), "the sky's view");

  const auto sampler = WaterSampler();
  const auto correlation = [&](float time_off) {
    scene.SetCamera(rows, {camera[0], camera[1], camera[2]}, level[1] + time_off);
    DrawWater(PLANE, scene.pixels[PLANE].Get(), nullptr, sampler);
    const auto drawn = Read<Half4>(scene.targets[0].Get());
    std::array<double, 2> result;
    for (int axis = 0; axis < 2; ++axis) {
      double count = 0., a = 0., b = 0., aa = 0., bb = 0., ab = 0.;
      for (size_t at = 0; at < drawn.size(); ++at) {
        if (inside[at] == 0 || Half(drawn[at][0]) == -1.f) continue;
        const double ours = Half(drawn[at][axis * 2]);
        const double theirs = ((recorded[at] >> (axis == 0 ? 16 : 0)) & 255u) / 255.;
        count += 1.;
        a += ours;
        b += theirs;
        aa += ours * ours;
        bb += theirs * theirs;
        ab += ours * theirs;
      }
      result[axis] = ((ab * count) - (a * b)) / std::sqrt(((aa * count) - (a * a)) * ((bb * count) - (b * b)));
    }
    return result;
  };
  const auto off = correlation(0.1f);
  Bar(!(off[0] >= 0.98 && off[1] >= 0.98), std::format("T0 planted fault F13 the water's time .1 s off, must be red: {:.4f} {:.4f}", off[0], off[1]));
  const auto right = correlation(0.f);
  Bar(right[0] >= 0.98 && right[1] >= 0.98, std::format("T0 the drawn river's normal against the recorded one: x {:.4f}, z {:.4f}", right[0], right[1]));

  // The picture: a column four abreast across the view, 7 to 10 m before the eye, and two files of horses the other way at 14 and 16 m.
  const double wide = std::hypot(rows[12], rows[14]);
  const std::array<double, 2> ahead = {rows[12] / wide, rows[14] / wide};
  const std::array<double, 2> aside = {ahead[1], -ahead[0]};
  const auto waved = PixelShader(WithSurface(water::PatchWaterWaves(MadeWater(game_shaders, PLANE, SURFACE_STEP).code, *std::ranges::find(WATERS, PLANE, &water::WaterShader::hash)), PLANE), "the picture's plane");
  const Pushes pushes;
  const auto picture = [&](const char* name, ID3D11PixelShader* pixel, ID3D11ShaderResourceView* waves) {
    DrawWater(PLANE, pixel, waves, sampler);
    Save(std::format("picture_{}.bin", name), Read<Half4>(scene.targets[3].Get()));
  };
  picture("game", scene.pixels[PLANE].Get(), nullptr);
  for (const auto& [name, size] : {std::pair{"2048", wading::WHOLE_SIZE}, std::pair{"1024", wading::SMALL_SIZE}}) {
    auto field = MakeField(size);
    for (int frame = 1; frame <= 360; ++frame) {
      const double before_picture = (360 - frame) / 60.;
      std::vector<Disturbance> walkers;
      const auto walk = [&](double distance, double along, double speed) {
        const double side = along - (speed * before_picture);
        walkers.push_back({.place = {(camera[0] + (ahead[0] * distance) + (aside[0] * side)) / size.metres, (camera[2] + (ahead[1] * distance) + (aside[1] * side)) / size.metres},
                           .push = wading::PushOf(static_cast<float>(std::abs(speed) / 60.), size)});
      };
      for (int man = 0; man < 160; ++man) walk(7. + (man % 4) + (0.2 * std::sin(man * 1.7)), 5. - ((man / 4) * 1.) + (0.2 * std::sin(man * 2.9)), SPEED_OF_MEN);
      for (int horse = 0; horse < 12; ++horse) walk(14. + (2. * (horse % 2)), -4. + ((horse / 2) * 4.) + ((horse % 2) * 1.5), -6.);
      Frame(&field, pushes, camera[0], camera[2], 1.f / 60.f, walkers);
    }
    context->ClearState();
    picture(name, waved.Get(), field.shown.Get());
    Save(std::format("shown_{}.bin", name), Read<Half4>(field.shown.Get()));
  }
  Save("picture_eye.bin", std::vector<double>{camera[0], camera[2], ahead[0], ahead[1]});
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("FAIL setup: tests.exe <src\\games\\twattila> <the game's .cso folder> <river_normal.dds> <recorded river> <out>\n");
    return 1;
  }
  source_folder = argv[1];
  const fs::path game_shaders = argv[2];
  out = argv[5];
  fs::create_directories(out);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  water::water_shaders = WATERS;
  MakeScene(game_shaders, argv[3]);
  MakeWaters(game_shaders, source_folder);
  scene.refraction = ViewOf(Texture(W / 2, H / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE).Get());
  scene.SetWater(EYE[0], EYE[2], SURFACE);
  scene.SetSun(45., 40.);
  SeamTests();
  FadeTests();
  TimeTests();
  PushersTests();
  ShaderTests(game_shaders);
  RiverTests(game_shaders, argv[4]);
  StepTests();

  ComPtr<ID3D11InfoQueue> messages;
  size_t errors = 0;
  if (SUCCEEDED(device.As(&messages))) {
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<std::byte> room(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(room.data());
      messages->GetMessage(index, message, &bytes);
      // The maps' shaders keep the game's other outputs, into nothing: "This is OK" (D3D11).
      if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING || message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET) continue;
      if (++errors <= 12) std::printf("  debug: %s\n", message->pDescription);
    }
  }
  Bar(messages && errors == 0, std::format("the debug layer: {} errors and warnings", errors));
  std::printf("WADING WAVES: %s (%d), peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, tw_test::PrivateGb(true));
  return failures;
}
