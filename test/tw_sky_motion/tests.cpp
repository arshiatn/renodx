// The sky at infinity (src/games/twattila aa_dlaa_prepare.cs_5_0.hlsl, aa_taa_resolve.cs_5_0.hlsl: TW_AA_SKY_AT_INFINITY) on the graphics
// card, on recorded frames of Attila at 3840 x 2160 (frames.py): their depth, the draws' own motion, the cameras the add-on uploaded.
// "Today" = the same files with the switch at 0 (their bytes are the ones before the change: run.ps1). "Doubles" = a pixel's
// direction (its far point less its near point) through both frames' matrices, in doubles.
// Bars, written before any data (Z418 A1 - A5, Z431 A6 - A10 and T1; A8's form changed after its first run, 12-27: N\z462\review.md 1);
// each has a planted fault that must turn it red:
// S0 (set-up) today's motion at the sky is what the add-on handed on in the recorded frame, every sky pixel within .001 pixel.
// A1 the camera travels: every pixel of depth 1 within .001 pixel of doubles (what an object's own motion covers left out: under .1 %).
// A2 there, against the clouds' own places: middle at most .04 pixel, most at most .10.
// A3 the camera turns alone: every sky pixel within .005 pixel of today's.
// A4 the camera stands: exactly 0 at the sky.
// A5 depth under 1: the motion byte for byte today's; the colour and the depth handed on too, at every pixel.
// A6 the horizon (3 x 3 pixels hold the sky and land, over 1,000 of them): the sky's side as A1, the land's byte for byte today's.
// A7 turn and travel in one frame (the turning frames' cameras, last frame's eye moved by p2_sky's step): the sky within .001 pixel of doubles.
// A8 the second way of CamerasFromEye (the game's matrices, from the map's origin; each frame's own eye and p2_sky's, 1.4 km out): the sky
//    never farther from the matrices-from-the-eye's doubles than today's by more than .001 pixel (tw_before_tonemap B18's form); a
//    standing camera exactly 0. Printed beside it, no bar: how far it is from the doubles of the rounded matrices it gets.
// A9 the campaign map: the motion byte for byte today's, and no pixel of depth 1 in the depth that the pass reads (no fault: nothing happens).
// A10 render scale 50 and 67 % (a depth drawn at that size, in the corner of the display's texture): every sky pixel within .001 pixel of doubles.
// T1 our TAA: the full history weight at every pixel whose 3 x 3 is sky and whose history texel was sky; where the 3 x 3 holds land, the
//    result byte for byte today's; the distances kept for the next frame at every pixel.
// tests.exe <twattila folder> dry: every shader and every fault compiled, no device. tests.exe <twattila folder> <frames.txt>: all of it.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;
using Vector4 = std::array<double, 4>;
using Matrix = std::array<double, 16>;  // rows on column vectors
using Motion = std::array<float, 2>;

constexpr UINT WIDTH = 3840, HEIGHT = 2160;
constexpr uint32_t SKY = 0xFFFFFFu;  // the 24-bit depth 1
constexpr size_t TAA_FLOATS = 60;    // aa.hlsli aa_taa: three matrices, projection_z (48), history weight (50), reset (51), object motion (55)
constexpr float HISTORY_WEIGHT = 0.9f;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

struct Frame {
  std::string name;
  std::string camera;                       // travel, turn, still, campaign
  std::array<float, TAA_FLOATS + 3> taa{};  // as uploaded; behind it the camera's place on the map
  std::vector<uint32_t> depth;              // 24 bits
  std::vector<uint8_t> own;                 // 1: the draws' own motion covers the pixel (motion.hlsli MotionDepthMatches)
  std::vector<double> clouds;               // places from the eye, x y z
  std::string handed_file;
  ComPtr<ID3D11ShaderResourceView> depth_view, drawn_motion_view, drawn_depth_view;
};

// The cameras of one dispatch: the three matrices as uploaded.
struct Cameras {
  std::array<float, 48> uploaded{};
  Matrix now{}, inverse{}, before{};  // the same in doubles: what the truth is taken from
};

struct Verdict {
  bool held = false;
  std::string numbers;
};

struct Replacement {
  std::string_view old_text, new_text;
};

// A planted fault: the bar that must turn red, on which frame.
struct Fault {
  std::string_view name, bar, frame;
  bool taa = false;
  std::vector<Replacement> replacements;
};

constexpr std::string_view PREPARE = "aa_dlaa_prepare.cs_5_0.hlsl", RESOLVE = "aa_taa_resolve.cs_5_0.hlsl";
constexpr std::string_view DIRECTION = "world = float4(world.xyz - close.xyz / close.w, 0.f);";
constexpr std::string_view EXPECTED = "(nearest_depth == 1.f) ? g_taa_projection_z.y / (1.f - g_taa_projection_z.x) : before.w;";
constexpr std::string_view RESULT = "t_rw_result[pixel] = NearestHalf(float4(all(isfinite(result)) ? result : own, current.a));";
// The history's weight, the expected distance, the kept one and whether the history lies on the screen in the picture's place.
constexpr std::string_view MARKS = "t_rw_result[pixel] = float4(weight, expected, previous_distance, (all(history_uv >= 0.f) && all(history_uv <= 1.f)) ? 1.f : 0.f);";

static const std::vector<Fault> FAULTS = {
    {.name = "the point on the far plane stays a point", .bar = "A1", .frame = "p2_sky", .replacements = {{DIRECTION, "world = float4(world.xyz - close.xyz / close.w, 1.f);"}}},
    {.name = "the branch asks for depth 0", .bar = "A1", .frame = "p2_sky", .replacements = {{"if (depth == 1.f && world.w", "if (depth == 0.f && world.w"}}},
    {.name = "the point on the far plane stays a point", .bar = "A2", .frame = "p2_sky", .replacements = {{DIRECTION, "world = float4(world.xyz - close.xyz / close.w, 1.f);"}}},
    {.name = "the sky stands still on the screen", .bar = "A3", .frame = "b195_a", .replacements = {{"const float4 before = mul(world, g_taa_previous_view_projection);", "const float4 before = (world.w == 0.f) ? mul(world, g_taa_view_projection) : mul(world, g_taa_previous_view_projection);"}}},
    {.name = "the branch stands behind this frame's projection", .bar = "A4", .frame = "p1", .replacements = {{"  const float4 now = mul(world, g_taa_view_projection);\n", ""}, {"#if TW_AA_SKY_AT_INFINITY\n  // Less", "  const float4 now = mul(world, g_taa_view_projection);\n#if TW_AA_SKY_AT_INFINITY\n  // Less"}}},
    {.name = "depth nearly 1 is sky too", .bar = "A5", .frame = "p2_sky", .replacements = {{"if (depth == 1.f && world.w", "if (depth >= 0.9999f && world.w"}}},
    {.name = "the sky's depth handed on as 0", .bar = "A5", .frame = "b195_a", .replacements = {{"t_rw_depth[pixel] = depth;", "t_rw_depth[pixel] = (depth == 1.f) ? 0.f : depth;"}}},
    {.name = "depth nearly 1 is sky too", .bar = "A6", .frame = "p2_sky", .replacements = {{"if (depth == 1.f && world.w", "if (depth >= 0.9999f && world.w"}}},
    {.name = "the near point through last frame's matrix", .bar = "A7", .frame = "b195_a", .replacements = {{"0.f, 1.f), g_taa_inverse_view_projection);\n    world", "0.f, 1.f), g_taa_previous_view_projection);\n    world"}}},
    {.name = "the near point left out", .bar = "A8", .frame = "b195_a", .replacements = {{DIRECTION, "world = float4(world.xyz, 0.f);"}}},
    {.name = "a filtered copy of the depth", .bar = "A10", .frame = "p2_sky"},  // the test's own copy
    {.name = "TAA expects the direction's own length", .bar = "T1", .frame = "b195_b", .taa = true, .replacements = {{EXPECTED, "before.w;"}}},
    {.name = "TAA expects a normalised direction's length", .bar = "T1", .frame = "p2_sky", .taa = true, .replacements = {{EXPECTED, "before.w;"}, {DIRECTION, "world = float4(normalize(world.xyz - close.xyz / close.w), 0.f);"}}},
    {.name = "TAA takes the sky's distance for land too", .bar = "T1", .frame = "p2_sky", .taa = true, .replacements = {{EXPECTED, "g_taa_projection_z.y / (1.f - g_taa_projection_z.x);"}}},
};

[[noreturn]] static void Stop(const std::string& reason) {
  std::printf("NOTHING JUDGED: %s\nSKY MOTION: FAILED\n", reason.c_str());
  std::exit(2);
}

// A shader of `folder` with its texts replaced (each there exactly once), `switch_value` the TW_AA_SKY_AT_INFINITY it gets.
static ComPtr<ID3DBlob> Compile(const std::filesystem::path& folder, std::string_view file, const std::vector<Replacement>& replacements, const char* switch_value) {
  const std::string path = (folder / file).string();
  std::ifstream stream(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), {});
  std::erase(text, '\r');
  for (const auto& [old_text, new_text] : replacements) {
    const size_t at = text.find(old_text);
    if (at == std::string::npos || text.find(old_text, at + 1) != std::string::npos) Stop(std::format("{}: not there exactly once: {}", file, old_text));
    text.replace(at, old_text.size(), new_text);
  }
  const std::array<D3D_SHADER_MACRO, 2> defines = {{{.Name = "TW_AA_SKY_AT_INFINITY", .Definition = switch_value}, {}}};
  ComPtr<ID3DBlob> code, errors;
  if (FAILED(D3DCompile(text.data(), text.size(), path.c_str(), defines.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    Stop(std::format("{} does not compile: {}", file, errors ? static_cast<const char*>(errors->GetBufferPointer()) : ""));
  }
  return code;
}

static ComPtr<ID3D11ComputeShader> MakeShader(const std::filesystem::path& folder, std::string_view file, const std::vector<Replacement>& replacements, const char* switch_value) {
  const auto code = Compile(folder, file, replacements, switch_value);
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))) Stop("no compute shader");
  return shader;
}

static std::vector<uint8_t> ReadFile(const std::string& path, size_t bytes) {
  std::vector<uint8_t> data(bytes);
  std::ifstream stream(path, std::ios::binary);
  if (!stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(bytes))) Stop("not read whole: " + path);
  return data;
}

static ComPtr<ID3D11ShaderResourceView> Picture(DXGI_FORMAT format, DXGI_FORMAT view_format, UINT pixel_bytes, const void* data) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = WIDTH * pixel_bytes};
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = view_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(device->CreateTexture2D(&desc, &initial, &texture)) || FAILED(device->CreateShaderResourceView(texture.Get(), &view_desc, &view))) Stop("no picture");
  return view;
}

static ComPtr<ID3D11ShaderResourceView> DepthPicture(const std::vector<uint32_t>& depth) {
  return Picture(DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, 4, depth.data());
}

// Targets that every dispatch shares: u0 - u2 of either shader, each with the copy that the processor reads.
struct Target {
  UINT pixel_bytes = 0;
  ComPtr<ID3D11Texture2D> texture, staging;
  ComPtr<ID3D11UnorderedAccessView> view;
};

static Target MakeTarget(DXGI_FORMAT format, UINT pixel_bytes) {
  Target target = {.pixel_bytes = pixel_bytes};
  D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  const HRESULT made = device->CreateTexture2D(&desc, nullptr, &target.texture);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  if (FAILED(made) || FAILED(device->CreateTexture2D(&desc, nullptr, &target.staging)) || FAILED(device->CreateUnorderedAccessView(target.texture.Get(), nullptr, &target.view))) {
    Stop("no target");
  }
  return target;
}

template <typename Pixel>
static std::vector<Pixel> Read(const Target& target) {
  std::vector<Pixel> pixels(size_t{WIDTH} * HEIGHT);
  context->CopyResource(target.staging.Get(), target.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (sizeof(Pixel) != target.pixel_bytes || FAILED(context->Map(target.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) Stop("a target can not be read");
  for (size_t y = 0; y < HEIGHT; ++y) {
    std::memcpy(pixels.data() + y * WIDTH, static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch, WIDTH * sizeof(Pixel));
  }
  context->Unmap(target.staging.Get(), 0);
  return pixels;
}

static void Dispatch(ID3D11ComputeShader* shader, const std::vector<ID3D11ShaderResourceView*>& views, const std::vector<const Target*>& targets,
                     const std::array<float, TAA_FLOATS>& taa, UINT width, UINT height) {
  // aa.hlsli aa_settings: the metrics, the scene's own light (g_dlaa_debug.w 2).
  std::array<float, 24> settings = {1.f / static_cast<float>(width), 1.f / static_cast<float>(height), static_cast<float>(width), static_cast<float>(height)};
  settings[19] = 2.f;
  std::array<ComPtr<ID3D11Buffer>, 2> buffers;
  const auto make = [](const float* data, size_t count, ComPtr<ID3D11Buffer>* buffer) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(count * sizeof(float)), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    if (FAILED(device->CreateBuffer(&desc, &initial, buffer->GetAddressOf()))) Stop("no constants");
  };
  make(settings.data(), settings.size(), &buffers[0]);
  make(taa.data(), taa.size(), &buffers[1]);
  std::vector<ID3D11UnorderedAccessView*> uavs;
  for (const Target* target : targets) {
    constexpr std::array<float, 4> UNWRITTEN = {-777.f, -777.f, -777.f, -777.f};
    context->ClearUnorderedAccessViewFloat(target->view.Get(), UNWRITTEN.data());
    uavs.push_back(target->view.Get());
  }
  const std::array<ID3D11Buffer*, 2> constants = {buffers[0].Get(), buffers[1].Get()};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), nullptr);
  context->CSSetConstantBuffers(0, 2, constants.data());
  context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  context->ClearState();
}

static Vector4 Apply(const Matrix& m, const Vector4& v) {
  Vector4 result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t k = 0; k < 4; ++k) result[row] += m[row * 4 + k] * v[k];
  }
  return result;
}

static Matrix Doubles(const float* values) {
  Matrix m = {};
  std::copy_n(values, 16, m.begin());
  return m;
}

// The matrices of `frame` as its add-on uploaded them; with `before` in last frame's place.
static Cameras Recorded(const Frame& frame) {
  Cameras cameras = {.now = Doubles(frame.taa.data()), .inverse = Doubles(frame.taa.data() + 16), .before = Doubles(frame.taa.data() + 32)};
  std::copy_n(frame.taa.begin(), 48, cameras.uploaded.begin());
  return cameras;
}

// Where a place or direction moves in pixels from this frame to last frame's picture (x right, y down).
static std::array<double, 2> MotionOf(const Cameras& cameras, const Vector4& place, UINT width, UINT height) {
  const Vector4 now = Apply(cameras.now, place), before = Apply(cameras.before, place);
  return {(before[0] / before[3] - now[0] / now[3]) * 0.5 * width, (before[1] / before[3] - now[1] / now[3]) * -0.5 * height};
}

// A sky pixel's true motion: its direction's.
static std::array<double, 2> SkyMotion(const Cameras& cameras, UINT x, UINT y, UINT width, UINT height) {
  const double clip_x = (x + 0.5) / width * 2.0 - 1.0, clip_y = 1.0 - (y + 0.5) / height * 2.0;
  const Vector4 far_point = Apply(cameras.inverse, {clip_x, clip_y, 1.0, 1.0}), near_point = Apply(cameras.inverse, {clip_x, clip_y, 0.0, 1.0});
  Vector4 direction = {};
  for (size_t axis = 0; axis < 3; ++axis) direction[axis] = far_point[axis] / far_point[3] - near_point[axis] / near_point[3];
  return MotionOf(cameras, direction, width, height);
}

static double Apart(const Motion& motion, const std::array<double, 2>& truth) {
  const double apart = std::hypot(motion[0] - truth[0], motion[1] - truth[1]);
  return std::isfinite(apart) ? apart : 1e30;
}

static double Middle(std::vector<double> values) {
  if (values.empty()) return -1.0;
  std::ranges::nth_element(values, values.begin() + static_cast<ptrdiff_t>(values.size() / 2));
  return values[values.size() / 2];
}

// How far the sky's motion is from the truth of `cameras`: every pixel of depth 1 in the picture's corner `width` x `height`, the draws' own left out.
struct SkyError {
  size_t pixels = 0, own = 0;
  double most = 0.0, middle = 0.0;
};
static SkyError JudgeSky(const std::vector<Motion>& motion, const std::vector<uint32_t>& depth, const std::vector<uint8_t>* own, const Cameras& cameras, UINT width, UINT height) {
  SkyError error;
  std::vector<double> apart;
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const size_t index = size_t{y} * WIDTH + x;
      if (depth[index] != SKY) continue;
      if (own != nullptr && (*own)[index] != 0) {
        ++error.own;
        continue;
      }
      apart.push_back(Apart(motion[index], SkyMotion(cameras, x, y, width, height)));
      error.most = std::max(error.most, apart.back());
    }
  }
  error.pixels = apart.size();
  error.middle = Middle(std::move(apart));
  return error;
}

struct Shaders {
  ComPtr<ID3D11ComputeShader> today, now;              // aa_dlaa_prepare
  ComPtr<ID3D11ComputeShader> taa_today, taa_now;      // aa_taa_resolve
  ComPtr<ID3D11ComputeShader> marks_today, marks_now;  // its weights (MARKS)
};

struct Test {
  std::vector<Frame> frames;
  Target colour, depth, motion;             // aa_dlaa_prepare's u0 - u2
  Target result, distance;                  // aa_taa_resolve's u0, u1
  ComPtr<ID3D11ShaderResourceView> noise, other_noise;

  const Frame& Named(std::string_view name) const {
    const auto found = std::ranges::find(frames, name, &Frame::name);
    if (found == frames.end()) Stop(std::format("no frame {}", name));
    return *found;
  }

  std::vector<Motion> MotionBy(ID3D11ComputeShader* shader, const Frame& frame, const Cameras& cameras, bool with_own) const {
    std::array<float, TAA_FLOATS> taa = {};
    std::ranges::copy(cameras.uploaded, taa.begin());
    Dispatch(shader, {noise.Get(), frame.depth_view.Get(), nullptr, (with_own ? frame.drawn_motion_view.Get() : nullptr), (with_own ? frame.drawn_depth_view.Get() : nullptr)},
             {&colour, &depth, &motion}, taa, WIDTH, HEIGHT);
    return Read<Motion>(motion);
  }

  // `nearly` (A10's planted fault): the depth is a filtered copy.
  Verdict Judge(std::string_view bar, const Frame& frame, const Shaders& shaders, bool nearly = false) const;
  Verdict JudgeTaa(const Frame& frame, const Shaders& shaders) const;
};

// Whether the 3 x 3 pixels around one (clamped to the picture, as aa_taa_resolve's) hold the sky, and land.
static std::pair<bool, bool> Around(const std::vector<uint32_t>& depth, UINT x, UINT y) {
  bool sky = false, land = false;
  for (int dy = -1; dy <= 1; ++dy) {
    for (int dx = -1; dx <= 1; ++dx) {
      const auto u = static_cast<size_t>(std::clamp(static_cast<int>(x) + dx, 0, static_cast<int>(WIDTH) - 1));
      const auto v = static_cast<size_t>(std::clamp(static_cast<int>(y) + dy, 0, static_cast<int>(HEIGHT) - 1));
      const bool is_sky = depth[v * WIDTH + u] == SKY;
      sky = sky || is_sky;
      land = land || !is_sky;
    }
  }
  return {sky, land};
}

Verdict Test::Judge(std::string_view bar, const Frame& frame, const Shaders& shaders, bool nearly) const {
  const size_t pixels = size_t{WIDTH} * HEIGHT;
  const Cameras recorded = Recorded(frame);
  if (bar == "T1") return JudgeTaa(frame, shaders);
  if (bar == "S0") {
    const auto today = MotionBy(shaders.today.Get(), frame, recorded, true);
    const auto file = ReadFile(frame.handed_file, pixels * 16);
    size_t sky = 0, same = 0;
    double most = 0.0;
    for (size_t index = 0; index < pixels; ++index) {
      Motion handed = {};
      std::memcpy(handed.data(), file.data() + index * 16, 8);
      same += (std::memcmp(handed.data(), today[index].data(), 8) == 0) ? 1 : 0;
      if (frame.depth[index] != SKY || frame.own[index] != 0) continue;
      ++sky;
      most = std::max(most, Apart(today[index], {handed[0], handed[1]}));
    }
    return {.held = most <= 0.001 && (sky != 0 || frame.camera == "campaign"),
            .numbers = std::format("{} sky pixels at most {:.6f} pixel from the recorded motion; {:.3f} % of the whole picture bit-equal", sky, most, 100.0 * static_cast<double>(same) / static_cast<double>(pixels))};
  }
  if (bar == "A1") {
    const auto now = JudgeSky(MotionBy(shaders.now.Get(), frame, recorded, true), frame.depth, &frame.own, recorded, WIDTH, HEIGHT);
    const auto today = JudgeSky(MotionBy(shaders.today.Get(), frame, recorded, true), frame.depth, &frame.own, recorded, WIDTH, HEIGHT);
    return {.held = now.pixels > 1000 && now.own * 1000 < now.pixels && now.most <= 0.001,
            .numbers = std::format("{} sky pixels ({} with an object's own motion left out): middle {:.6f}, most {:.6f} pixel from doubles; today middle {:.4f}, most {:.4f}", now.pixels, now.own, now.middle, now.most, today.middle, today.most)};
  }
  if (bar == "A2") {
    const auto now = MotionBy(shaders.now.Get(), frame, recorded, true), today = MotionBy(shaders.today.Get(), frame, recorded, true);
    std::vector<double> apart, apart_today;
    for (size_t at = 0; at + 2 < frame.clouds.size(); at += 3) {
      const Vector4 place = {frame.clouds[at], frame.clouds[at + 1], frame.clouds[at + 2], 1.0};
      const Vector4 clip = Apply(recorded.now, place);
      const double x = (clip[0] / clip[3] * 0.5 + 0.5) * WIDTH, y = (0.5 - clip[1] / clip[3] * 0.5) * HEIGHT;
      if (!(clip[3] > 0.0 && x >= 0.0 && x < WIDTH && y >= 0.0 && y < HEIGHT)) continue;
      const size_t index = static_cast<size_t>(y) * WIDTH + static_cast<size_t>(x);
      if (frame.depth[index] != SKY || frame.own[index] != 0) continue;
      const auto truth = MotionOf(recorded, place, WIDTH, HEIGHT);
      apart.push_back(Apart(now[index], truth));
      apart_today.push_back(Apart(today[index], truth));
    }
    if (apart.empty()) return {.numbers = "no cloud in the open sky"};
    const double most = *std::ranges::max_element(apart), most_today = *std::ranges::max_element(apart_today);
    const size_t places = apart.size();
    const double middle = Middle(std::move(apart));
    return {.held = places > 1000 && middle <= 0.04 && most <= 0.10,
            .numbers = std::format("{} places of clouds: middle {:.4f}, most {:.4f} pixel from their own motion; today middle {:.4f}, most {:.4f}", places, middle, most, Middle(std::move(apart_today)), most_today)};
  }
  if (bar == "A3" || bar == "A4" || bar == "A5" || bar == "A6" || bar == "A9") {
    const auto now = MotionBy(shaders.now.Get(), frame, recorded, true);
    const auto now_colour = Read<uint64_t>(colour);
    const auto now_depth = Read<uint32_t>(depth);
    const auto today = MotionBy(shaders.today.Get(), frame, recorded, true);
    size_t sky = 0, land = 0, land_differs = 0, not_zero = 0, edge_sky = 0, edge_land = 0, edge_land_differs = 0;
    double from_today = 0.0, edge_most = 0.0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t index = size_t{y} * WIDTH + x;
        const bool is_sky = frame.depth[index] == SKY;
        const bool differs = std::memcmp(now[index].data(), today[index].data(), 8) != 0;
        if (bar == "A6") {
          const auto [holds_sky, holds_land] = Around(frame.depth, x, y);
          if (!holds_sky || !holds_land || frame.own[index] != 0) continue;
          if (is_sky) {
            ++edge_sky;
            edge_most = std::max(edge_most, Apart(now[index], SkyMotion(recorded, x, y, WIDTH, HEIGHT)));
          } else {
            ++edge_land;
            edge_land_differs += differs ? 1 : 0;
          }
        } else if (is_sky && frame.own[index] == 0) {
          ++sky;
          from_today = std::max(from_today, Apart(now[index], {today[index][0], today[index][1]}));
          not_zero += (now[index][0] != 0.f || now[index][1] != 0.f) ? 1 : 0;
        } else if (!is_sky) {
          ++land;
          land_differs += differs ? 1 : 0;
        }
      }
    }
    if (bar == "A3") return {.held = sky > 1000 && from_today <= 0.005, .numbers = std::format("{} sky pixels at most {:.6f} pixel from today's", sky, from_today)};
    if (bar == "A4") return {.held = sky > 1000 && not_zero == 0, .numbers = std::format("{} of {} sky pixels move", not_zero, sky)};
    if (bar == "A6") {
      return {.held = edge_sky > 1000 && edge_land > 1000 && edge_most <= 0.001 && edge_land_differs == 0,
              .numbers = std::format("{} sky pixels at the edge at most {:.6f} pixel from doubles, {} of {} land pixels there differ from today's", edge_sky, edge_most, edge_land_differs, edge_land)};
    }
    if (bar == "A9") return {.held = land == pixels && land_differs == 0, .numbers = std::format("{} pixels of depth 1, {} of {} motions differ from today's", pixels - land, land_differs, land)};
    const bool colour_same = now_colour == Read<uint64_t>(colour), depth_same = now_depth == Read<uint32_t>(depth);
    return {.held = land > 1000 && land_differs == 0 && colour_same && depth_same,
            .numbers = std::format("{} of {} land motions differ from today's; colour {}, depth {}", land_differs, land, (colour_same ? "the same bytes" : "DIFFERS"), (depth_same ? "the same bytes" : "DIFFERS"))};
  }
  if (bar == "A7") {
    // Last frame's eye in p2_sky, seen from this frame's: where its last view-projection's x, y and w are 0 (Cramer's rule).
    const Matrix travel = Recorded(Named("p2_sky")).before;
    const auto determinant = [](const std::array<std::array<double, 3>, 3>& m) {
      return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    };
    std::array<std::array<double, 3>, 3> rotation = {};
    std::array<double, 3> right = {}, step = {};
    constexpr std::array<size_t, 3> ROWS = {0, 1, 3};
    for (size_t row = 0; row < 3; ++row) {
      std::copy_n(travel.begin() + static_cast<ptrdiff_t>(ROWS[row] * 4), 3, rotation[row].begin());
      right[row] = -travel[ROWS[row] * 4 + 3];
    }
    for (size_t axis = 0; axis < 3; ++axis) {
      auto replaced = rotation;
      for (size_t row = 0; row < 3; ++row) replaced[row][axis] = right[row];
      step[axis] = determinant(replaced) / determinant(rotation);
    }
    Cameras both = recorded;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t axis = 0; axis < 3; ++axis) both.before[row * 4 + 3] -= recorded.before[row * 4 + axis] * step[axis];
      both.uploaded[32 + row * 4 + 3] = static_cast<float>(both.before[row * 4 + 3]);
    }
    both.before = Doubles(both.uploaded.data() + 32);
    const auto now = JudgeSky(MotionBy(shaders.now.Get(), frame, both, false), frame.depth, nullptr, both, WIDTH, HEIGHT);
    const auto today = JudgeSky(MotionBy(shaders.today.Get(), frame, both, false), frame.depth, nullptr, both, WIDTH, HEIGHT);
    return {.held = now.pixels > 1000 && now.most <= 0.001,
            .numbers = std::format("a step of {:.3f} m in the turn: {} sky pixels, middle {:.6f}, most {:.6f} pixel from doubles; today middle {:.4f}, most {:.4f}", std::hypot(step[0], step[1], step[2]), now.pixels, now.middle, now.most, today.middle, today.most)};
  }
  if (bar == "A8") {
    // p from the map's origin = p from the eye + eye: the rows take the eye off, the inverse puts it on.
    Verdict verdict = {.held = true};
    for (const Frame* place : {&frame, &Named("p2_sky")}) {
      Cameras origin = recorded;
      const std::array<double, 3> eye = {place->taa[TAA_FLOATS], place->taa[TAA_FLOATS + 1], place->taa[TAA_FLOATS + 2]};
      for (size_t row = 0; row < 4; ++row) {
        double now_shift = recorded.now[row * 4 + 3], before_shift = recorded.before[row * 4 + 3];
        for (size_t axis = 0; axis < 3; ++axis) {
          now_shift -= recorded.now[row * 4 + axis] * eye[axis];
          before_shift -= recorded.before[row * 4 + axis] * eye[axis];
          origin.uploaded[16 + axis * 4 + row] = static_cast<float>(recorded.inverse[axis * 4 + row] + eye[axis] * recorded.inverse[12 + row]);
        }
        origin.uploaded[row * 4 + 3] = static_cast<float>(now_shift);
        origin.uploaded[32 + row * 4 + 3] = static_cast<float>(before_shift);
      }
      origin.now = Doubles(origin.uploaded.data());
      origin.inverse = Doubles(origin.uploaded.data() + 16);
      origin.before = Doubles(origin.uploaded.data() + 32);
      const auto motion_now = MotionBy(shaders.now.Get(), frame, origin, false), motion_today = MotionBy(shaders.today.Get(), frame, origin, false);
      const auto now = JudgeSky(motion_now, frame.depth, nullptr, origin, WIDTH, HEIGHT);
      const auto from_eye = JudgeSky(motion_now, frame.depth, nullptr, recorded, WIDTH, HEIGHT), today = JudgeSky(motion_today, frame.depth, nullptr, recorded, WIDTH, HEIGHT);
      size_t moves = 0;
      for (size_t index = 0; index < pixels; ++index) moves += (frame.depth[index] == SKY && (motion_now[index][0] != 0.f || motion_now[index][1] != 0.f)) ? 1 : 0;
      verdict.held = verdict.held && now.pixels > 1000 && from_eye.most <= today.most + 0.001 && (frame.camera != "still" || moves == 0);
      verdict.numbers += std::format("the eye {:.0f} m from the origin: {} sky pixels at most {:.6f} pixel from the matrices from the eye, today's {:.6f}, {} move (from the rounded matrices' doubles most {:.6f}); ",
                                     std::hypot(eye[0], eye[1], eye[2]), now.pixels, from_eye.most, today.most, moves, now.most);
    }
    return verdict;
  }
  if (bar == "A10") {
    Verdict verdict = {.held = true};
    for (const auto& [width, height] : {std::pair{1920u, 1080u}, std::pair{2573u, 1447u}}) {
      std::vector<uint32_t> drawn(pixels, 0u), copied(pixels, 0u);
      for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
          const double u = (x + 0.5) * WIDTH / width, v = (y + 0.5) * HEIGHT / height;
          drawn[size_t{y} * WIDTH + x] = frame.depth[static_cast<size_t>(v) * WIDTH + static_cast<size_t>(u)];
        }
      }
      for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
          const size_t index = size_t{y} * WIDTH + x, right = (x + 1 < width) ? 1 : 0, down = (y + 1 < height) ? WIDTH : 0;
          copied[index] = nearly ? static_cast<uint32_t>((uint64_t{drawn[index]} + drawn[index + right] + drawn[index + down] + drawn[index + right + down]) / 4) : drawn[index];
        }
      }
      const auto view = DepthPicture(copied);
      std::array<float, TAA_FLOATS> taa = {};
      std::ranges::copy(recorded.uploaded, taa.begin());
      Dispatch(shaders.now.Get(), {noise.Get(), view.Get()}, {&colour, &depth, &motion}, taa, width, height);
      const auto now = JudgeSky(Read<Motion>(motion), drawn, nullptr, recorded, width, height);
      verdict.held = verdict.held && now.pixels > 1000 && now.most <= 0.001;
      verdict.numbers += std::format("{} x {}: {} sky pixels, middle {:.6f}, most {:.6f} pixel from doubles; ", width, height, now.pixels, now.middle, now.most);
    }
    return verdict;
  }
  Stop(std::format("no bar {}", bar));
}

Verdict Test::JudgeTaa(const Frame& frame, const Shaders& shaders) const {
  // The frame before where it was recorded too, else this one: the camera hardly moved.
  const Frame& last = Named(frame.name == "b195_b" ? "b195_a" : (frame.name == "pan_b" ? "pan_a" : frame.name));
  std::array<float, TAA_FLOATS> taa = {};
  std::copy_n(frame.taa.begin(), TAA_FLOATS, taa.begin());
  taa[50] = HISTORY_WEIGHT;
  taa[51] = 0.f;
  taa[55] = 0.f;
  std::vector<float> kept(last.depth.size());
  std::ranges::transform(last.depth, kept.begin(), [&](uint32_t depth) { return taa[49] / (static_cast<float>(depth) / static_cast<float>(SKY) - taa[48]); });
  const float sky_distance = taa[49] / (1.f - taa[48]);
  const auto kept_view = Picture(DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, 4, kept.data());
  const auto run = [&](const ComPtr<ID3D11ComputeShader>& shader) {
    Dispatch(shader.Get(), {noise.Get(), other_noise.Get(), frame.depth_view.Get(), kept_view.Get()}, {&result, &distance}, taa, WIDTH, HEIGHT);
    return std::pair{Read<std::array<float, 4>>(result), Read<uint32_t>(distance)};
  };
  const auto [now, now_distance] = run(shaders.taa_now);
  const auto [today, today_distance] = run(shaders.taa_today);
  const auto marks = run(shaders.marks_now).first;
  const auto marks_today = run(shaders.marks_today).first;
  size_t sky = 0, less = 0, less_today = 0, land = 0, land_differs = 0;
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const size_t index = size_t{y} * WIDTH + x;
      if (Around(frame.depth, x, y).second) {
        ++land;
        land_differs += (std::memcmp(now[index].data(), today[index].data(), 16) != 0) ? 1 : 0;
      } else if (marks[index][3] == 1.f && std::fabs(marks[index][2] - sky_distance) <= 1e-5f * sky_distance) {
        ++sky;
        less += (marks[index][0] != HISTORY_WEIGHT) ? 1 : 0;
        less_today += (marks_today[index][0] != HISTORY_WEIGHT) ? 1 : 0;
      }
    }
  }
  const bool distances_same = now_distance == today_distance;
  return {.held = sky > 1000 && less == 0 && land > 1000 && land_differs == 0 && distances_same,
          .numbers = std::format("{} sky pixels with a sky history (last frame {}): {} with less of it, today {} ({:.1f} %); {} of {} pixels near land differ from today's; distances {}", sky, last.name, less, less_today,
                                 100.0 * static_cast<double>(less_today) / static_cast<double>(std::max<size_t>(sky, 1)), land_differs, land, (distances_same ? "the same bytes" : "DIFFER"))};
}

static ComPtr<ID3D11ShaderResourceView> Noise(uint32_t seed) {
  std::vector<uint16_t> values(size_t{WIDTH} * HEIGHT * 4);
  for (uint16_t& value : values) {
    seed = seed * 1664525u + 1013904223u;
    value = static_cast<uint16_t>(0x3000u + (seed >> 19));  // half floats from .125 to just under 32
  }
  return Picture(DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, values.data());
}

static Frame LoadFrame(const std::string& line) {
  std::vector<std::string> fields;
  std::istringstream stream(line);
  for (std::string field; std::getline(stream, field, '|');) fields.push_back(field);
  if (fields.size() != 12 || fields[2] != std::to_string(WIDTH) || fields[3] != std::to_string(HEIGHT)) Stop("frames.txt: " + line);
  const size_t pixels = size_t{WIDTH} * HEIGHT;
  Frame frame = {.name = fields[0], .camera = fields[1], .depth = std::vector<uint32_t>(pixels), .own = std::vector<uint8_t>(pixels), .handed_file = fields[9]};
  const auto depth_file = ReadFile(fields[4], pixels * 4);
  std::memcpy(frame.depth.data(), depth_file.data(), pixels * 4);
  frame.depth_view = DepthPicture(frame.depth);
  for (uint32_t& depth : frame.depth) depth &= SKY;
  const auto drawn = [&](size_t field, ComPtr<ID3D11ShaderResourceView>* view) {
    const auto format = static_cast<DXGI_FORMAT>(std::stoi(fields[field]));
    const UINT pixel_bytes = (format == DXGI_FORMAT_R32G32_FLOAT) ? 8 : 4;
    auto data = ReadFile(fields[field + 1], pixels * pixel_bytes);
    *view = Picture(format, format, pixel_bytes, data.data());
    return std::pair{std::move(data), pixel_bytes};
  };
  drawn(5, &frame.drawn_motion_view);
  const auto [drawn_depth, depth_bytes] = drawn(7, &frame.drawn_depth_view);
  for (size_t index = 0; index < pixels; ++index) {
    float written = 0.f;
    std::memcpy(&written, drawn_depth.data() + index * depth_bytes, 4);
    frame.own[index] = (written != 0.f && std::fabs(std::fabs(written) - static_cast<float>(frame.depth[index]) / static_cast<float>(SKY)) <= 3.999358e-6f) ? 1 : 0;
  }
  const auto cameras = ReadFile(fields[10], frame.taa.size() * 4);
  std::memcpy(frame.taa.data(), cameras.data(), cameras.size());
  const auto clouds = ReadFile(fields[11], static_cast<size_t>(std::filesystem::file_size(fields[11])));
  frame.clouds.resize(clouds.size() / 8);
  if (!clouds.empty()) std::memcpy(frame.clouds.data(), clouds.data(), clouds.size());
  return frame;
}

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  const std::filesystem::path folder = argv[1];
  const std::vector<Replacement> marked = {{RESULT, MARKS}};
  const auto with_marks = [&](std::vector<Replacement> replacements) {
    replacements.push_back(marked[0]);
    return replacements;
  };
  if (std::string_view(argv[2]) == "dry") {
    for (const char* value : {"0", "1"}) {
      Compile(folder, PREPARE, {}, value);
      Compile(folder, RESOLVE, {}, value);
      Compile(folder, RESOLVE, marked, value);
    }
    for (const Fault& fault : FAULTS) Compile(folder, (fault.taa ? RESOLVE : PREPARE), (fault.taa ? with_marks(fault.replacements) : fault.replacements), "1");
    std::printf("SKY MOTION: dry run, every shader and %zu planted faults compile\n", FAULTS.size());
    return 0;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) Stop("no device");
  Test test = {.colour = MakeTarget(DXGI_FORMAT_R16G16B16A16_FLOAT, 8), .depth = MakeTarget(DXGI_FORMAT_R32_FLOAT, 4), .motion = MakeTarget(DXGI_FORMAT_R32G32_FLOAT, 8),
               .result = MakeTarget(DXGI_FORMAT_R32G32B32A32_FLOAT, 16), .distance = MakeTarget(DXGI_FORMAT_R32_FLOAT, 4), .noise = Noise(1), .other_noise = Noise(2)};
  std::ifstream list(argv[2]);
  for (std::string line; std::getline(list, line);) test.frames.push_back(LoadFrame(line));
  const Shaders shaders = {.today = MakeShader(folder, PREPARE, {}, "0"), .now = MakeShader(folder, PREPARE, {}, "1"),
                           .taa_today = MakeShader(folder, RESOLVE, {}, "0"), .taa_now = MakeShader(folder, RESOLVE, {}, "1"),
                           .marks_today = MakeShader(folder, RESOLVE, marked, "0"), .marks_now = MakeShader(folder, RESOLVE, marked, "1")};
  int failures = 0;
  const auto print = [&](std::string_view row, bool passed, const std::string& numbers) {
    std::printf("%s %s: %s\n", (passed ? "PASS" : "FAIL"), std::string(row).c_str(), numbers.c_str());
    failures += passed ? 0 : 1;
  };
  for (const Frame& frame : test.frames) {
    std::vector<std::string_view> bars = {"S0"};
    const auto add = [&](std::initializer_list<std::string_view> more) { bars.insert(bars.end(), more); };
    if (frame.camera == "travel") add({"A1", "A5", "A6", "A8"});
    if (frame.camera == "turn") add({"A3", "A5", "A7", "A8"});
    if (frame.camera == "still") add({"A4", "A5", "A8", "T1"});
    if (frame.camera == "campaign") add({"A9"});
    if (frame.name == "p2_sky") add({"A2", "A10", "T1"});
    if (frame.name == "b195_b" || frame.name == "pan_b") add({"T1"});
    for (const std::string_view bar : bars) {
      const auto [held, numbers] = test.Judge(bar, frame, shaders);
      print(std::format("{} {}", bar, frame.name), held, numbers);
    }
  }
  for (const Fault& fault : FAULTS) {
    Shaders planted = shaders;
    if (fault.taa) {
      planted.taa_now = MakeShader(folder, RESOLVE, fault.replacements, "1");
      planted.marks_now = MakeShader(folder, RESOLVE, with_marks(fault.replacements), "1");
    } else {
      planted.now = MakeShader(folder, PREPARE, fault.replacements, "1");
    }
    const auto [held, numbers] = test.Judge(fault.bar, test.Named(fault.frame), planted, fault.bar == "A10");
    print(std::format("FAULT {} {} ({})", fault.bar, fault.frame, fault.name), !held, numbers);
  }
  if (const HRESULT removed = device->GetDeviceRemovedReason(); FAILED(removed)) print("the device", false, "lost");
  std::printf("%zu planted faults, %.1f GB of memory at most\n", FAULTS.size(), tw_test::PrivateGb(true));
  std::printf(failures == 0 ? "SKY MOTION: ALL PASSED\n" : "SKY MOTION: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
