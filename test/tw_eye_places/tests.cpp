// Step P's test (R-2354 / R-2381, d_v16_eye_1220.md 5.1, 6.1, 6.3): every place from this frame's eye, on the card, against
// doubles. Fed: the camera constants as the game makes them (float32, 0 / 300 m / 1 km from the map's origin, a camera that
// moves 0.17 m and turns 0.005 rad a frame, a new jitter each frame) through the add-on's own JitterCamera, and depths of the
// 24-bit steps the game's buffer has, 3 to 30 m and 30 to 300 m, 3840 x 2160, near 1 m, far 13,008.5 m.
// Arms: "today": the tree's rt_positions.cs_5_0.hlsl with rt_core.hpp's constants of today: it must MISS (the bars see the old
//   code). "text": the design's text (design_text.hlsl) with the constants of its section 5.1: it must pass (the bars are
//   met by a right build). "tree": the tree's rt_positions_eye.cs_5_0.hlsl with UploadedRowsFromEye of anti_aliasing.hpp and
//   GlobalPlace, EyePlace, LastPixel cut out of dlaa_helper\rt_camera.hlsli, once they exist; a tree without them says so,
//   and fails with -Require (step P's gate has to ask it so: a tree with a part of the step says PASS else).
//   Fed by this test and so not judged in the tree: who fills rt_eye, history_step, rt_jitter's words (JitterWords here) and
//   rt_positions' inverse (EyeConstants here); E5 and E7 are this test's own arithmetic. The block the add-on really sends is
//   tw_nrd_jitter's, tw_fg_camera's and step P's own frames' (E6p).
// Bars (bars_r2 / r3 / r4 and v16_1220, written before any data; 99.9 % of the pixels, the largest of the three axes):
//   E1   at 300 m and 1 km at most 1.25 x the same error at the origin.
//   E1f  nowhere worse than the form that takes the depth from the near plane (1.02 x: two draws of the same numbers).
//   E1j  at most 1e-5 m (3 to 30 m) and 1e-4 m (30 to 300 m), and w (the distance) as near. CONTROLS: rows without the jitter
//        at least 100 x worse; rows half a pixel off miss.
//   SKY  a depth of 1 gives 0 0 0 0; the sun texture's texel 1 is 0 0 0 1 (the camera in the places' own frame).
//   SEA  the campaign's sea: a pixel below it lies on it (E1j's limits), others untouched. CONTROL: the line left out.
//   E5   a place kept one frame and moved by the step: within 1.1 x E1's error of the same place (here its limit, E1j's), and at
//        most one float32 step of the band's far end worse than before the step. CONTROL: no step.
//   E7   the camera's move read from last frame's rows seen from this frame's eye (frame_history::RowsFromEye, stored in
//        float32): within 1e-6 m. CONTROL: read from the rows as uploaded.
//   E8   a placed instance's row less the eye is the doubles' difference rounded once, all of 300,000. CONTROL: a row kept from
//        the eye and moved by the step each frame differs within 100 frames: at the world's origin, and at 300 m and 1 km for
//        places 30 to 300 m away. (Changed after run 1, which asked it everywhere of x alone and found none at 300 m and 1 km:
//        near the eye both float32 steps are coarser there than their difference's, the sums are exact, the fault does no
//        harm; printed. The bar itself never moved.)
//   J1r  the last pixel, by the motion, the jitter and what JitterCamera's float32 sum adds, is the texel of last frame's
//        picture that holds the point: >= 99.9 %. CONTROLS: without that rest a miss at 1 km, near; without the jitter <= 80 %.
//   G0   without an eye (w 0) GlobalPlace and EyePlace give the place's own bits, -0 too. CONTROL: a plain sum.
//   JB   one camera sent both ways, its jitter in the words (Attila's: rt_jitter, rows without it) or in the matrix (words 0):
//        FrameJitterOf (dlaa_helper\camera_rows.hpp) gives the same whole jitter within 2e-3 pixel, last frame's projection with
//        LastPictureShift the texel that holds the point for >= 99.9 % both ways, LastPixel too (at the origin: far from it the
//        matrix alone does not tell the float32 rest, J1r's control). CONTROL, planted: the whole jitter in the projection:
//        <= 80 % for the camera with it in the matrix. (Bars written before its first run, 12-22.)
//   V1   the view depth each draw writes (step V, R-2381; dxbc.hpp AddSurfaceTargets, rt_positions_eye): a mesh of tilted triangles,
//        its float32 corners in the map's frame, drawn into a 24-bit depth with a pixel shader the add-on patched, its places made by the
//        tree's shader, against the triangle's own plane in doubles; and in the same run RTXDI FullSample's way (its functions read from the SDK
//        and compiled as they stand): at most 1.25 x her error, along the ray and off the plane, at 99.9 % of the pixels. CONTROLS: the 24-bit
//        depth alone (printed at 3 to 30 m; must miss at 30 to 300 m), clip z where the view depth belongs (planted, must miss
//        everywhere), a plant's mark (the same places to the bit).
//   FN   the drawn triangle's own normal each draw writes (step N, R-2381; dxbc.hpp WriteFace, object_motion.hpp DrawnFaceRows): triangles tilted 0 to
//        80 degrees to the view, equal-sided and 1 : 20, 1.5 to 1,200 pixels, against their own planes in doubles, sorted by their smallest height on the
//        picture; 99.9 % of the pixels at most: 12 pixels and more 2e-3 rad (1 km from the origin 1e-2), 3 to 12: 2e-3, 1.5 to 3: 1e-2. Three cells
//        were known to miss before any run (bars_r5, their predictions in FACE_MISSES): at most 1.25 x it and no worse than RTXDI's line on the
//        interpolated place of the map. It looks to the camera: cosine > -1e-3 everywhere, > 0 at 99.9 %, tilts to 89.99 degrees too. Packed as Donut
//        packs it (the same texel at 99.9 %), read back by the helper as Donut reads it (1e-6). CONTROLS, planted: the cross product turned; the rows of a
//        camera one degree further on.
//   J2 and J2e are test\tw_nrd_settings's, E10 test\tw_fg_camera's, E2 / E3 / E4 / R1 step M's, N1 step N's.
// tests.exe <this folder> <twattila folder> [require] [<RTXDI's GBufferHelpers.hlsli> [<Donut's utils.hlsli>]]
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include <embed/shaders.h>

extern "C" __declspec(dllexport) const char* const NAME = "Places from the eye test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

namespace {

using Microsoft::WRL::ComPtr;
namespace aa = twattila::anti_aliasing;
namespace fs = std::filesystem;
using Vector = std::array<double, 3>;
using Matrix = std::array<double, 16>;

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr double NEAR_PLANE = 1.0;
constexpr double FAR_PLANE = 13008.5;
constexpr double X_SCALE = 0.8829;
constexpr double Y_SCALE = 1.5697;
constexpr std::array<double, 3> DISTANCES = {0.0, 300.0, 1000.0};
constexpr std::array<std::array<double, 2>, 2> BANDS = {{{3.0, 30.0}, {30.0, 300.0}}};
constexpr std::array<double, 2> E1J = {1e-5, 1e-4};
constexpr int FRAMES = 4;
constexpr UINT GRID = 3;  // every third pixel each way is judged: 922 k a frame

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;
std::mt19937_64 generator(1221);

void Require(bool good, const std::string& what) {
  if (!good) throw std::runtime_error(what);
}

void Bar(bool holds, const std::string& text) {
  std::printf("  %s %s\n", (holds ? "ok  " : "FAIL"), text.c_str());
  failures += (holds ? 0 : 1);
}

double Uniform(double low, double high) { return std::uniform_real_distribution<double>(low, high)(generator); }

std::string ReadText(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// "THE_FUNCTIONS" is `functions`; any other include a file of `folder`.
struct Includes : ID3DInclude {
  fs::path folder;
  std::string functions;
  std::vector<std::string> kept;
  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, const char* name, const void*, const void** data, UINT* bytes) noexcept override {
    kept.push_back(std::string(name) == "THE_FUNCTIONS" ? functions : ReadText(folder / name));
    *data = kept.back().data();
    *bytes = static_cast<UINT>(kept.back().size());
    return kept.back().empty() ? E_FAIL : S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close(const void*) noexcept override { return S_OK; }
};

ComPtr<ID3D11ComputeShader> Compile(const fs::path& file, const std::string& functions = "", const std::vector<const char*>& defines = {}) {
  Includes includes;
  includes.folder = file.parent_path();
  includes.functions = functions;
  includes.kept.reserve(64);
  std::vector<D3D_SHADER_MACRO> macros;
  for (const char* define : defines) macros.push_back({define, "1"});
  macros.push_back({nullptr, nullptr});
  const std::string text = ReadText(file);
  Require(!text.empty(), "missing: " + file.string());
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> messages;
  const HRESULT result = D3DCompile(text.data(), text.size(), file.string().c_str(), macros.data(), &includes, "main", "cs_5_0",
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), messages.GetAddressOf());
  Require(SUCCEEDED(result), file.string() + ": " + (messages ? static_cast<const char*>(messages->GetBufferPointer()) : "not compiled"));
  ComPtr<ID3D11ComputeShader> shader;
  Require(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf())), "a shader");
  return shader;
}

// A function's whole text in `source` ("<type> <name>(" at a line's start to its closing brace); empty: not there.
std::string FunctionText(const std::string& source, const std::string& name) {
  for (size_t at = source.find(name + "("); at != std::string::npos; at = source.find(name + "(", at + 1)) {
    const size_t line = source.rfind('\n', at) + 1;
    const std::string before = source.substr(line, at - line);
    if (before.empty() || before.find_first_of("/=(;,.+-*&|!") != std::string::npos || before.starts_with(' ') || before.starts_with("return")) continue;
    size_t depth = 0;
    for (size_t end = source.find('{', at); end < source.size(); ++end) {
      depth += (source[end] == '{' ? 1 : 0);
      if (source[end] == '}' && --depth == 0) return source.substr(line, end + 1 - line) + "\n";
    }
  }
  return {};
}

struct Pose {
  Vector eye;
  double yaw;
  double pitch;
};

// Attila's battles lie this way from the origin (a recording's eye: -812.8, 92.4, 424.2).
Pose PoseAt(double metres, int frame) {
  constexpr Vector WAY = {-0.8818, 0.1002, 0.4602};
  const double yaw = 0.7;
  const double pitch = -0.2;
  const Vector right = {std::cos(yaw), 0, -std::sin(yaw)};
  const Vector ahead = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  Pose pose = {.yaw = yaw + (0.005 * frame), .pitch = pitch};
  for (size_t axis = 0; axis < 3; ++axis) pose.eye[axis] = (WAY[axis] * metres) + (frame * ((0.15 * right[axis]) + (0.08 * ahead[axis])));
  return pose;
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t at = 0; at < 4; ++at) product[(row * 4) + column] += a[(row * 4) + at] * b[(at * 4) + column];
    }
  }
  return product;
}

std::array<double, 4> Apply(const Matrix& rows, const std::array<double, 4>& point) {
  std::array<double, 4> result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t at = 0; at < 4; ++at) result[row] += rows[(row * 4) + at] * point[at];
  }
  return result;
}

Matrix Inverse(const Matrix& rows) {
  const auto inverse = aa::internal::Inverse(std::span<const double, 16>(rows));
  Require(inverse.has_value(), "rows without an inverse");
  return *inverse;
}

std::array<float, 16> Floats(const Matrix& rows) {
  std::array<float, 16> stored;
  std::ranges::transform(rows, stored.begin(), [](double element) { return static_cast<float>(element); });
  return stored;
}

Matrix Doubles(const std::array<float, 16>& rows) {
  Matrix wide;
  std::ranges::copy(rows, wide.begin());
  return wide;
}

ComPtr<ID3D11Buffer> camera_buffer;

// A frame's camera: the game's float32 registers for `pose` given to the add-on's JitterCamera, which notes it.
struct Seen {
  aa::internal::Camera camera;
  std::array<float, 16> uploaded = {};  // the view-projection rows in the buffer after it
  std::array<double, 2> jitter = {};    // render pixels, x right, y down
};

Seen See(const Pose& pose) {
  const double cy = std::cos(pose.yaw), sy = std::sin(pose.yaw), cp = std::cos(pose.pitch), sp = std::sin(pose.pitch);
  const std::array<Vector, 3> axes = {{{cy, 0, -sy}, {-sy * sp, cp, -cy * sp}, {sy * cp, sp, cy * cp}}};
  Matrix view = {};
  view[15] = 1;
  for (size_t row = 0; row < 3; ++row) {
    for (size_t axis = 0; axis < 3; ++axis) {
      view[(row * 4) + axis] = axes[row][axis];
      view[(row * 4) + 3] -= axes[row][axis] * pose.eye[axis];
    }
  }
  constexpr double SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  const Matrix projection = {X_SCALE, 0, 0, 0, 0, Y_SCALE, 0, 0, 0, 0, SCALE, -SCALE * NEAR_PLANE, 0, 0, 1, 0};
  const Matrix view_projection = Multiply(projection, view);
  std::array<float, aa::internal::CAMERA_BYTES / 4> registers = {};
  const auto store = [&](size_t index, const Matrix& rows) { std::ranges::copy(Floats(rows), registers.begin() + static_cast<std::ptrdiff_t>(index * 4)); };
  store(aa::internal::PROJECTION, projection);
  store(aa::internal::INVERSE_PROJECTION, Inverse(projection));
  store(aa::internal::VIEW_PROJECTION, view_projection);
  store(aa::internal::INVERSE_VIEW_PROJECTION, Inverse(view_projection));
  for (size_t axis = 0; axis < 3; ++axis) registers[axis] = static_cast<float>(pose.eye[axis]);
  registers[3] = 1.f;
  for (const size_t index : {aa::internal::SCREEN_SIZE, aa::internal::VIEWPORT}) {
    std::ranges::copy(std::array<float, 4>{float(W), float(H), 1.f / float(W), 1.f / float(H)}, registers.begin() + static_cast<std::ptrdiff_t>(index * 4));
  }
  auto& runtime = aa::internal::runtime;
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.display_width = W;
    runtime.display_height = H;
    runtime.jitter = {static_cast<float>(Uniform(-0.5, 0.5)), static_cast<float>(Uniform(-0.5, 0.5))};
    runtime.uploads.clear();
    ++runtime.frame;
  }
  Require(aa::internal::JitterCamera(camera_buffer.Get(), reinterpret_cast<std::byte*>(registers.data())) && runtime.uploads.size() == 1
              && runtime.uploads[0].camera.valid && runtime.uploads[0].camera.jitter_clip[0] != 0.f,
          "JitterCamera did not take the camera");
  Seen seen = {.camera = runtime.uploads[0].camera};
  std::copy_n(registers.begin() + (aa::internal::VIEW_PROJECTION * 4), 16, seen.uploaded.begin());
  seen.jitter = {seen.camera.jitter_clip[0] * W * 0.5, seen.camera.jitter_clip[1] * H * -0.5};
  return seen;
}

Matrix FromEye(const std::array<float, 16>& rows, const std::array<float, 3>& eye) { return twattila::frame_history::RowsFromEye(rows, eye); }

// anti_aliasing.hpp's own rows as uploaded, from the eye (step P): found by its name once the tree has it.
template <typename Camera>
std::optional<Matrix> TreeRows(const Camera& camera) {
  if constexpr (requires { UploadedRowsFromEye(camera); }) {
    const auto rows = UploadedRowsFromEye(camera);
    Matrix copy;
    std::ranges::copy(rows, copy.begin());
    return copy;
  } else {
    return std::nullopt;
  }
}

// rt_core.hpp PositionConstants' layout.
struct Constants {
  std::array<float, 16> inverse_view_projection;
  std::array<float, 4> camera;
  std::array<uint32_t, 4> size;
};

// Section 5.1: the depth from the far plane, the inverse in doubles, float32 once.
Constants EyeConstants(Matrix rows, const std::array<float, 3>& eye, bool far_plane, bool campaign) {
  if (far_plane) {
    for (size_t column = 0; column < 4; ++column) rows[8 + column] -= rows[12 + column];
  }
  return {.inverse_view_projection = Floats(Inverse(rows)), .camera = {eye[0], eye[1], eye[2], 1.f}, .size = {W, H, (campaign ? 1u : 0u), 0u}};
}

struct Textures {
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11Texture2D> positions;
  ComPtr<ID3D11UnorderedAccessView> positions_view;
  ComPtr<ID3D11Texture2D> positions_read;
  ComPtr<ID3D11Texture2D> sun;
  ComPtr<ID3D11UnorderedAccessView> sun_view;
  ComPtr<ID3D11Texture2D> sun_read;
  ComPtr<ID3D11Buffer> constants;
};
Textures textures;

void MakeTextures() {
  const auto texture = [](UINT width, UINT height, DXGI_FORMAT format, UINT bind, D3D11_USAGE usage, ComPtr<ID3D11Texture2D>* made) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = usage, .BindFlags = bind, .CPUAccessFlags = (usage == D3D11_USAGE_STAGING) ? static_cast<UINT>(D3D11_CPU_ACCESS_READ) : 0u};
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, made->GetAddressOf())), "a texture");
  };
  texture(W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, &textures.depth);
  texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, &textures.positions);
  texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D11_USAGE_STAGING, &textures.positions_read);
  texture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, &textures.sun);
  texture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D11_USAGE_STAGING, &textures.sun_read);
  Require(SUCCEEDED(device->CreateShaderResourceView(textures.depth.Get(), nullptr, textures.depth_view.GetAddressOf()))
              && SUCCEEDED(device->CreateUnorderedAccessView(textures.positions.Get(), nullptr, textures.positions_view.GetAddressOf()))
              && SUCCEEDED(device->CreateUnorderedAccessView(textures.sun.Get(), nullptr, textures.sun_view.GetAddressOf())),
          "views");
  const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, textures.constants.GetAddressOf())), "constants");
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = aa::internal::CAMERA_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  Require(SUCCEEDED(device->CreateBuffer(&camera_desc, nullptr, camera_buffer.GetAddressOf())), "a camera's buffer");
}

// The positions of `depths` by `shader`: every GRID-th pixel's.
struct Drawn {
  std::vector<std::array<float, 4>> places;
  std::array<float, 4> texel_one = {};
};

// `inputs`: the depth and what the draws wrote, instead of the textures' depth; `own_constants` instead of `constants`.
Drawn Positions(ID3D11ComputeShader* shader, const Constants& constants, const std::optional<std::array<ID3D11ShaderResourceView*, 2>>& inputs = std::nullopt,
                ID3D11Buffer* own_constants = nullptr) {
  context->UpdateSubresource(textures.constants.Get(), 0, nullptr, &constants, 0, 0);
  constexpr std::array<float, 4> JUNK = {-7.f, -7.f, -7.f, -7.f};
  context->ClearUnorderedAccessViewFloat(textures.positions_view.Get(), JUNK.data());
  context->ClearUnorderedAccessViewFloat(textures.sun_view.Get(), JUNK.data());
  const std::array<ID3D11UnorderedAccessView*, 2> outputs = {textures.positions_view.Get(), textures.sun_view.Get()};
  context->CSSetShader(shader, nullptr, 0);
  const std::array<ID3D11ShaderResourceView*, 2> views = inputs.value_or(std::array<ID3D11ShaderResourceView*, 2>{textures.depth_view.Get(), nullptr});
  ID3D11Buffer* const buffer = (own_constants != nullptr ? own_constants : textures.constants.Get());
  context->CSSetShaderResources(0, 2, views.data());
  context->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
  context->CSSetConstantBuffers(0, 1, &buffer);
  context->Dispatch(W / 8, H / 8, 1);
  context->ClearState();
  context->CopyResource(textures.positions_read.Get(), textures.positions.Get());
  context->CopyResource(textures.sun_read.Get(), textures.sun.Get());
  Drawn drawn;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(textures.positions_read.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the positions");
  for (UINT y = 0; y < H; y += GRID) {
    const auto* row = reinterpret_cast<const std::array<float, 4>*>(static_cast<const std::byte*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
    for (UINT x = 0; x < W; x += GRID) drawn.places.push_back(row[x]);
  }
  context->Unmap(textures.positions_read.Get(), 0);
  Require(SUCCEEDED(context->Map(textures.sun_read.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the sun texture");
  std::memcpy(drawn.texel_one.data(), static_cast<const std::array<float, 4>*>(mapped.pData) + 1, sizeof(drawn.texel_one));
  context->Unmap(textures.sun_read.Get(), 0);
  return drawn;
}

double Quantile(std::vector<double>* values, double share) {
  Require(!values->empty(), "no pixels");
  const auto at = values->begin() + static_cast<std::ptrdiff_t>(std::min<double>(share * static_cast<double>(values->size()), static_cast<double>(values->size() - 1)));
  std::nth_element(values->begin(), at, values->end());
  return *at;
}

// An arm: its shader, its constants of a frame, and whether its places are from the map's origin.
struct Arm {
  std::string name;
  ComPtr<ID3D11ComputeShader> shader;
  std::function<Constants(const Seen&, bool campaign)> constants;
  bool absolute = false;
};

struct Cell {
  double place = 0;     // the 99.9 % error in metres
  double distance = 0;  // w's
  bool sky = true;
  bool texel_one = true;
};

// Every arm on the same frames of one cell. `campaign`: the sea at y 0 under a camera 60 m above it, half the pixels below it.
std::vector<Cell> RunCell(const std::vector<Arm>& arms, double metres, const std::array<double, 2>& band, bool campaign) {
  std::vector<std::vector<double>> place_errors(arms.size());
  std::vector<std::vector<double>> distance_errors(arms.size());
  std::vector<Cell> cells(arms.size());
  std::vector<float> depths(size_t{W} * H);
  for (int frame = 0; frame < FRAMES; ++frame) {
    Pose pose = PoseAt(metres, frame);
    if (campaign) {
      pose.eye[1] = 60.0;
      pose.pitch = -0.9;
    }
    const Seen seen = See(pose);
    const auto& eye = seen.camera.position;
    constexpr double SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    for (float& depth : depths) {
      const double view_z = std::exp(Uniform(std::log(band[0]), std::log(band[1])));
      depth = static_cast<float>(std::round((SCALE - (SCALE * NEAR_PLANE / view_z)) * 16777215.0) / 16777215.0);
    }
    for (UINT x = 0; x < W; x += GRID * 97) depths[x] = 1.f;  // the sky
    context->UpdateSubresource(textures.depth.Get(), 0, nullptr, depths.data(), W * 4, 0);
    const Matrix inverse = Inverse(FromEye(seen.uploaded, eye));
    for (size_t index = 0; index < arms.size(); ++index) {
      const Arm& arm = arms[index];
      const Drawn drawn = Positions(arm.shader.Get(), arm.constants(seen, campaign));
      const std::array<float, 4> camera_there = (arm.absolute ? std::array<float, 4>{eye[0], eye[1], eye[2], 1.f} : std::array<float, 4>{0.f, 0.f, 0.f, 1.f});
      cells[index].texel_one = cells[index].texel_one && drawn.texel_one == camera_there;
      size_t at = 0;
      for (UINT y = 0; y < H; y += GRID) {
        for (UINT x = 0; x < W; x += GRID, ++at) {
          const auto& got = drawn.places[at];
          const double z = depths[(size_t{y} * W) + x];
          if (z >= 1.0) {
            cells[index].sky = cells[index].sky && got == std::array<float, 4>{};
            continue;
          }
          const auto truth = Apply(inverse, {((x + 0.5) / W * 2.0) - 1.0, 1.0 - ((y + 0.5) / H * 2.0), z, 1.0});
          Vector place = {truth[0] / truth[3], truth[1] / truth[3], truth[2] / truth[3]};
          if (campaign && place[1] < -double{eye[1]}) {
            const double share = -double{eye[1]} / place[1];
            for (double& axis : place) axis *= share;
          }
          double error = 0;
          for (size_t axis = 0; axis < 3; ++axis) {
            error = std::max(error, std::abs(double{got[axis]} - (arm.absolute ? double{eye[axis]} : 0.0) - place[axis]));
          }
          place_errors[index].push_back(std::isfinite(error) ? error : 1e30);
          distance_errors[index].push_back(std::abs(double{got[3]} - std::hypot(place[0], place[1], place[2])));
        }
      }
    }
  }
  for (size_t index = 0; index < arms.size(); ++index) {
    cells[index].place = Quantile(&place_errors[index], 0.999);
    cells[index].distance = Quantile(&distance_errors[index], 0.999);
  }
  return cells;
}

void TestPlaces(const fs::path& here, const fs::path& twattila_folder, bool with_tree) {
  const fs::path text = here / "design_text.hlsl";
  const auto of_text = Compile(text, "", {"PLACES"});
  const auto rows_of = [](const Seen& seen) { return FromEye(seen.uploaded, seen.camera.position); };
  std::vector<Arm> arms = {
      {"today", Compile(twattila_folder / "rt_positions.cs_5_0.hlsl"),
       [](const Seen& seen, bool campaign) {  // rt_core.hpp's constants of today
         const auto& eye = seen.camera.position;
         return Constants{.inverse_view_projection = seen.camera.inverse_view_projection, .camera = {eye[0], eye[1], eye[2], 1.f}, .size = {W, H, (campaign ? 1u : 0u), 0u}};
       }, true},
      {"text", of_text, [&](const Seen& seen, bool campaign) { return EyeConstants(rows_of(seen), seen.camera.position, true, campaign); }},
      {"near plane", Compile(text, "", {"PLACES", "FROM_NEAR_PLANE"}),
       [&](const Seen& seen, bool campaign) { return EyeConstants(rows_of(seen), seen.camera.position, false, campaign); }},
      {"no jitter", of_text,
       [](const Seen& seen, bool campaign) { return EyeConstants(FromEye(seen.camera.view_projection, seen.camera.position), seen.camera.position, true, campaign); }},
      {"half a pixel off", of_text,
       [&](const Seen& seen, bool campaign) {
         Matrix rows = rows_of(seen);
         for (size_t column = 0; column < 4; ++column) rows[column] += rows[12 + column] / W;
         return EyeConstants(rows, seen.camera.position, true, campaign);
       }},
      {"the sea left out", Compile(text, "", {"PLACES", "SEA_LEFT_OUT"}),
       [&](const Seen& seen, bool campaign) { return EyeConstants(rows_of(seen), seen.camera.position, true, campaign); }},
  };
  enum : size_t { TODAY, TEXT, NEAR_FORM, NO_JITTER, HALF_OFF, NO_SEA, TREE };
  if (with_tree) {
    arms.push_back({"tree", Compile(twattila_folder / "rt_positions_eye.cs_5_0.hlsl"),
                    [](const Seen& seen, bool campaign) { return EyeConstants(*TreeRows(seen.camera), seen.camera.position, true, campaign); }});
  }
  std::vector<size_t> judged = {TEXT};
  if (with_tree) judged.push_back(TREE);
  std::array<std::array<std::vector<Cell>, BANDS.size()>, DISTANCES.size()> all;
  for (size_t distance = 0; distance < DISTANCES.size(); ++distance) {
    for (size_t band = 0; band < BANDS.size(); ++band) {
      auto& cells = all[distance][band];
      cells = RunCell(arms, DISTANCES[distance], BANDS[band], false);
      const std::string where = std::format("{:4.0f} m from the origin, {:.0f} to {:.0f} m away", DISTANCES[distance], BANDS[band][0], BANDS[band][1]);
      for (const size_t arm : judged) {
        const Cell& own = cells[arm];
        const std::string who = arms[arm].name + ", " + where;
        Bar(own.place <= E1J[band] && own.distance <= E1J[band], std::format("E1j {}: {:.3g} m, its distance {:.3g} m (bar {:.0e})", who, own.place, own.distance, E1J[band]));
        Bar(own.place <= 1.02 * cells[NEAR_FORM].place, std::format("E1f {}: from the near plane {:.3g} m", who, cells[NEAR_FORM].place));
        if (distance != 0) {
          const double origin = all[0][band][arm].place;
          Bar(own.place <= 1.25 * origin, std::format("E1  {}: {:.2f} x the origin's (bar 1.25)", who, own.place / origin));
        }
        Bar(own.sky && own.texel_one, "SKY " + who);
      }
      Bar(cells[NO_JITTER].place >= 100.0 * cells[TEXT].place, std::format("CONTROL E1j without the jitter, {}: {:.3g} m, {:.0f} x worse (at least 100)", where,
                                                                           cells[NO_JITTER].place, cells[NO_JITTER].place / cells[TEXT].place));
      Bar(cells[HALF_OFF].place > E1J[band], std::format("CONTROL E1j half a pixel off, {}: {:.3g} m misses", where, cells[HALF_OFF].place));
      const double origin_today = all[0][band][TODAY].place;
      std::printf("       today, %s: %.3g m, its distance %.3g m, %.1f x its origin's\n", where.c_str(), cells[TODAY].place, cells[TODAY].distance, cells[TODAY].place / origin_today);
      if (DISTANCES[distance] == 1000.0) {
        Bar(cells[TODAY].place > E1J[band] && cells[TODAY].place > 1.25 * origin_today, "CONTROL E1 / E1j today's code misses, " + where);
      }
    }
  }
  const auto sea = RunCell(arms, 0.0, BANDS[1], true);
  for (const size_t arm : judged) Bar(sea[arm].place <= E1J[1], std::format("SEA {}: {:.3g} m (bar 1e-4)", arms[arm].name, sea[arm].place));
  Bar(sea[NO_SEA].place > E1J[1], std::format("CONTROL SEA left out: {:.3g} m misses", sea[NO_SEA].place));
}

// V1. The mesh: a triangle over each 48-pixel square of the picture, its corners at view depths of their own.
void TestViewDepth(const fs::path& here, const fs::path& twattila_folder, const fs::path& helpers) {
  namespace dxbc = twattila::dxbc;
  constexpr UINT SQUARE = 48;
  constexpr UINT FACES = (W / SQUARE) * (H / SQUARE);
  constexpr int DRAWN_FRAMES = 2;
  const std::string sdk = ReadText(helpers);
  const std::string hers = FunctionText(sdk, "GetMotionVector") + FunctionText(sdk, "ViewDepthToWorldPos");
  Bar(hers.find("o_viewDepth = clipPos.w;") != std::string::npos && hers.find("viewPos.xyz *= viewDepth;") != std::string::npos, "V1 RTXDI's functions are in " + helpers.string());
  const auto code_of = [&](const char* part, const char* target) {
    Includes includes;
    includes.functions = hers;
    includes.kept.reserve(4);
    const std::array<D3D_SHADER_MACRO, 2> macros = {{{part, "1"}, {nullptr, nullptr}}};
    const std::string text = ReadText(here / "view_depth.hlsl");
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> messages;
    const HRESULT result = D3DCompile(text.data(), text.size(), "view_depth.hlsl", macros.data(), &includes, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
                                      messages.GetAddressOf());
    Require(SUCCEEDED(result), std::string(part) + ": " + (messages ? static_cast<const char*>(messages->GetBufferPointer()) : "not compiled"));
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    return std::vector<uint8_t>(bytes, bytes + code->GetBufferSize());
  };
  const auto pixel_shader = [](const std::vector<uint8_t>& code) {
    ComPtr<ID3D11PixelShader> shader;
    Require(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "a pixel shader");
    return shader;
  };
  const auto vertex_shader = [](const std::vector<uint8_t>& code) {
    ComPtr<ID3D11VertexShader> shader;
    Require(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "a vertex shader");
    return shader;
  };
  const auto game_vertex_code = code_of("GAME_VS", "vs_5_0");
  const auto game_pixel_code = code_of("GAME_PS", "ps_5_0");
  const auto game_vertex = vertex_shader(game_vertex_code);
  const auto her_vertex = vertex_shader(code_of("HERS_VS", "vs_5_0"));
  const auto her_places_code = code_of("HERS_CS", "cs_5_0");
  ComPtr<ID3D11ComputeShader> her_places;
  Require(SUCCEEDED(device->CreateComputeShader(her_places_code.data(), her_places_code.size(), nullptr, her_places.GetAddressOf())), "her places");
  const auto tree_places = Compile(twattila_folder / "rt_positions_eye.cs_5_0.hlsl");
  struct Way {
    const char* name;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11ComputeShader> places;
    bool from_eye = true;
    bool with_own = true;
  };
  enum : size_t { TREE, PLANT, STORED, CLIP_Z, HERS };
  const std::array<Way, 5> ways = {{{"the draw's own", game_vertex, pixel_shader(dxbc::AddSurfaceTargets(game_pixel_code, false)), tree_places},
                                    {"a plant's", game_vertex, pixel_shader(dxbc::AddSurfaceTargets(game_pixel_code, true)), tree_places},
                                    {"the 24-bit depth alone", game_vertex, pixel_shader(dxbc::AddSurfaceTargets(game_pixel_code, false)), tree_places, true, false},
                                    {"clip z in its place", game_vertex, pixel_shader(code_of("CLIP_Z_PS", "ps_5_0")), tree_places},
                                    {"RTXDI's", her_vertex, pixel_shader(code_of("HERS_PS", "ps_5_0")), her_places, false}}};
  struct Target {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11ShaderResourceView> view;
  };
  const auto make_target = [](DXGI_FORMAT format) {
    Target made;
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, made.texture.GetAddressOf()))
                && SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, made.target.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.view.GetAddressOf())), "a target");
    return made;
  };
  const Target numbers = make_target(DXGI_FORMAT_R32_UINT);
  const Target own = make_target(DXGI_FORMAT_R32G32_FLOAT);
  ComPtr<ID3D11Texture2D> numbers_read;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_target;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11DepthStencilState> depth_less;
  ComPtr<ID3D11RasterizerState> both_sides;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> vertices;
  ComPtr<ID3D11Buffer> constants;
  struct DrawConstants {
    std::array<float, 16> rows;
    std::array<float, 16> world_to_clip;
    std::array<float, 16> clip_to_view;
    std::array<float, 16> view_to_world;
    std::array<float, 4> size;
  };
  constexpr D3D11_TEXTURE2D_DESC READ = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING,
                                         .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  constexpr D3D11_TEXTURE2D_DESC DEPTH = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1},
                                          .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  constexpr D3D11_DEPTH_STENCIL_VIEW_DESC DEPTH_TARGET = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC DEPTH_VIEW = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  constexpr D3D11_DEPTH_STENCIL_DESC LESS = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS};
  constexpr D3D11_RASTERIZER_DESC BOTH = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  constexpr D3D11_INPUT_ELEMENT_DESC PLACE = {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32_FLOAT};
  constexpr D3D11_BUFFER_DESC VERTICES = {.ByteWidth = FACES * 36, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = sizeof(DrawConstants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  Require(SUCCEEDED(device->CreateTexture2D(&READ, nullptr, numbers_read.GetAddressOf())) && SUCCEEDED(device->CreateTexture2D(&DEPTH, nullptr, depth.GetAddressOf()))
              && SUCCEEDED(device->CreateDepthStencilView(depth.Get(), &DEPTH_TARGET, depth_target.GetAddressOf()))
              && SUCCEEDED(device->CreateShaderResourceView(depth.Get(), &DEPTH_VIEW, depth_view.GetAddressOf()))
              && SUCCEEDED(device->CreateDepthStencilState(&LESS, depth_less.GetAddressOf())) && SUCCEEDED(device->CreateRasterizerState(&BOTH, both_sides.GetAddressOf()))
              && SUCCEEDED(device->CreateInputLayout(&PLACE, 1, game_vertex_code.data(), game_vertex_code.size(), layout.GetAddressOf()))
              && SUCCEEDED(device->CreateBuffer(&VERTICES, nullptr, vertices.GetAddressOf())) && SUCCEEDED(device->CreateBuffer(&CONSTANTS, nullptr, constants.GetAddressOf())),
          "V1's objects");
  const auto transposed = [](const Matrix& rows) {
    Matrix columns = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) columns[(column * 4) + row] = rows[(row * 4) + column];
    }
    return columns;
  };
  for (const double metres : DISTANCES) {
    for (size_t band = 0; band < BANDS.size(); ++band) {
      std::array<std::array<std::vector<double>, 2>, ways.size()> errors;  // along the ray, off the plane
      size_t plant_apart = 0;
      size_t other_faces = 0;
      for (int frame = 0; frame < DRAWN_FRAMES; ++frame) {
        const Pose pose = PoseAt(metres, frame);
        const Seen seen = See(pose);
        const auto& eye = seen.camera.position;
        const Matrix rows = Doubles(seen.uploaded);
        const Matrix from_eye = FromEye(seen.uploaded, eye);
        const Matrix inverse = Inverse(from_eye);
        // The corners: on the picture round the square, each at a depth of its own; in the map's frame, as float32.
        std::vector<std::array<float, 3>> corners;
        for (UINT face = 0; face < FACES; ++face) {
          const double x = ((face % (W / SQUARE)) + 0.5) * SQUARE;
          const double y = ((face / (W / SQUARE)) + 0.5) * SQUARE;
          const double view_z = std::exp(Uniform(std::log(BANDS[band][0]), std::log(BANDS[band][1])));
          const double turn = Uniform(0.0, 6.283185307179586);
          for (int corner = 0; corner < 3; ++corner) {
            const double angle = turn + (corner * 2.0943951023931953);
            const double w = view_z * Uniform(0.85, 1.15);
            const double ndc_x = ((x + (72.0 * std::cos(angle))) / W * 2.0) - 1.0;
            const double ndc_y = 1.0 - ((y + (72.0 * std::sin(angle))) / H * 2.0);
            // clip z of w: rows 2 and 3 are parallel but for their last elements.
            constexpr double SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
            const auto place = Apply(inverse, {ndc_x * w, ndc_y * w, (SCALE * w) - (SCALE * NEAR_PLANE), w});
            corners.push_back({static_cast<float>(place[0] + eye[0]), static_cast<float>(place[1] + eye[1]), static_cast<float>(place[2] + eye[2])});
          }
        }
        context->UpdateSubresource(vertices.Get(), 0, nullptr, corners.data(), 0, 0);
        // Her matrices: the same projection with its jitter, the view turned and moved apart (row vectors), each rounded once.
        const Matrix projection = [&] {
          constexpr double SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
          return Matrix{X_SCALE, 0, seen.camera.jitter_clip[0], 0, 0, Y_SCALE, seen.camera.jitter_clip[1], 0, 0, 0, SCALE, -SCALE * NEAR_PLANE, 0, 0, 1, 0};
        }();
        const double cy = std::cos(pose.yaw), sy = std::sin(pose.yaw), cp = std::cos(pose.pitch), sp = std::sin(pose.pitch);
        const Matrix view_to_world = {cy, -sy * sp, sy * cp, pose.eye[0], 0, cp, sp, pose.eye[1], -sy, -cy * sp, cy * cp, pose.eye[2], 0, 0, 0, 1};
        const DrawConstants draw = {.rows = seen.uploaded, .world_to_clip = Floats(transposed(rows)), .clip_to_view = Floats(transposed(Inverse(projection))),
                                    .view_to_world = Floats(transposed(view_to_world)), .size = {float(W), float(H), 1.f / float(W), 1.f / float(H)}};
        const Constants tree_constants = EyeConstants(*TreeRows(seen.camera), eye, true, false);
        std::array<std::vector<std::array<float, 4>>, ways.size()> places;
        std::vector<uint32_t> faces;
        for (size_t index = 0; index < ways.size(); ++index) {
          const Way& way = ways[index];
          constexpr std::array<float, 4> NONE = {};
          context->UpdateSubresource(constants.Get(), 0, nullptr, &draw, 0, 0);
          context->ClearRenderTargetView(numbers.target.Get(), NONE.data());
          context->ClearRenderTargetView(own.target.Get(), NONE.data());
          context->ClearDepthStencilView(depth_target.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
          std::array<ID3D11RenderTargetView*, 8> targets = {numbers.target.Get()};
          targets[dxbc::MOTION_DEPTH_TARGET] = own.target.Get();
          constexpr UINT STRIDE = 12;
          constexpr UINT OFFSET = 0;
          constexpr D3D11_VIEWPORT VIEWPORT = {.Width = W, .Height = H, .MaxDepth = 1.f};
          context->IASetInputLayout(layout.Get());
          context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
          context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
          context->VSSetShader(way.vertex.Get(), nullptr, 0);
          context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
          context->PSSetShader(way.pixel.Get(), nullptr, 0);
          context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
          context->RSSetState(both_sides.Get());
          context->RSSetViewports(1, &VIEWPORT);
          context->OMSetDepthStencilState(depth_less.Get(), 0);
          context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_target.Get());
          context->Draw(FACES * 3, 0);
          context->ClearState();
          const std::array<ID3D11ShaderResourceView*, 2> inputs = {depth_view.Get(), (way.with_own ? own.view.Get() : nullptr)};
          places[index] = Positions(way.places.Get(), tree_constants, inputs, (way.from_eye ? nullptr : constants.Get())).places;
          context->CopyResource(numbers_read.Get(), numbers.texture.Get());
          D3D11_MAPPED_SUBRESOURCE mapped = {};
          Require(SUCCEEDED(context->Map(numbers_read.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the faces");
          std::vector<uint32_t> drawn;
          for (UINT y = 0; y < H; y += GRID) {
            const auto* row = reinterpret_cast<const uint32_t*>(static_cast<const std::byte*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
            for (UINT x = 0; x < W; x += GRID) drawn.push_back(row[x]);
          }
          context->Unmap(numbers_read.Get(), 0);
          if (index == TREE) {
            faces = drawn;
          }
          size_t at = 0;
          for (UINT y = 0; y < H; y += GRID) {
            for (UINT x = 0; x < W; x += GRID, ++at) {
              // Two faces at one depth: either order is right, its own plane judges it.
              other_faces += (drawn[at] != faces[at] ? 1u : 0u);
              if (drawn[at] == 0) continue;
              std::array<Vector, 3> plane = {};
              for (size_t corner = 0; corner < 3; ++corner) {
                for (size_t axis = 0; axis < 3; ++axis) plane[corner][axis] = double{corners[((drawn[at] - 1) * 3) + corner][axis]} - double{eye[axis]};
              }
              const auto cross = [](const Vector& a, const Vector& b) { return Vector{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; };
              const auto dot = [](const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
              const auto less = [](const Vector& a, const Vector& b) { return Vector{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
              Vector normal = cross(less(plane[1], plane[0]), less(plane[2], plane[0]));
              const double length = std::sqrt(dot(normal, normal));
              for (double& axis : normal) axis /= length;
              const auto far_point = Apply(inverse, {((x + 0.5) / W * 2.0) - 1.0, 1.0 - ((y + 0.5) / H * 2.0), 0.5, 1.0});
              Vector ray = {far_point[0] / far_point[3], far_point[1] / far_point[3], far_point[2] / far_point[3]};
              const double reach = std::sqrt(dot(ray, ray));
              for (double& axis : ray) axis /= reach;
              const double hit = dot(normal, plane[0]) / dot(normal, ray);
              const auto& got = places[index][at];
              Vector off = {};
              for (size_t axis = 0; axis < 3; ++axis) off[axis] = double{got[axis]} - (way.from_eye ? 0.0 : double{eye[axis]}) - (ray[axis] * hit);
              const double along = std::abs(dot(off, ray));
              const double off_plane = std::abs(dot(off, normal));
              errors[index][0].push_back(std::isfinite(along) ? along : 1e30);
              errors[index][1].push_back(std::isfinite(off_plane) ? off_plane : 1e30);
            }
          }
        }
        for (size_t at = 0; at < places[TREE].size(); ++at) plant_apart += (places[TREE][at] != places[PLANT][at] ? 1u : 0u);
      }
      const std::string where = std::format("{:4.0f} m from the origin, {:.0f} to {:.0f} m away", metres, BANDS[band][0], BANDS[band][1]);
      std::array<std::array<double, 2>, ways.size()> worst = {};
      for (size_t index = 0; index < ways.size(); ++index) {
        for (size_t kind = 0; kind < 2; ++kind) worst[index][kind] = Quantile(&errors[index][kind], 0.999);
        std::printf("       V1 %s, %s: %.3g m along the ray, %.3g m off the plane\n", ways[index].name, where.c_str(), worst[index][0], worst[index][1]);
      }
      const auto holds = [&](size_t way) { return worst[way][0] <= 1.25 * worst[HERS][0] && worst[way][1] <= 1.25 * worst[HERS][1]; };
      Bar(holds(TREE), std::format("V1  {}: {:.2f} x RTXDI's along the ray, {:.2f} x off the plane (bar 1.25; {} pixels, {} of another face)", where, worst[TREE][0] / worst[HERS][0],
                                   worst[TREE][1] / worst[HERS][1], errors[TREE][0].size(), other_faces));
      Bar(plant_apart == 0, std::format("V1  a plant's mark changes no place, {}: {} apart", where, plant_apart));
      if (band == 1) {
        Bar(!holds(STORED), std::format("CONTROL V1 the 24-bit depth alone misses, {}: {:.1f} x along the ray", where, worst[STORED][0] / worst[HERS][0]));
      }
      Bar(!holds(CLIP_Z), std::format("PLANTED V1 clip z in its place misses, {}: {:.0f} x along the ray", where, worst[CLIP_Z][0] / worst[HERS][0]));
    }
  }
}

// The view of the frame whose rows a draw asks for (object_motion.hpp Shaders::drawn_rows).
std::optional<Matrix> asked_rows;

// FN. The three cells of bars_r5 that a right build misses too: metres from the origin, the height's class, the predictions (equal-sided, 1 : 20).
struct FaceMiss {
  double metres;
  size_t height;
  std::array<double, 2> predicted;
};
constexpr std::array<FaceMiss, 3> FACE_MISSES = {{{300.0, 1, {2.80e-3, 2.83e-3}}, {1000.0, 1, {1.05e-2, 9.5e-3}}, {1000.0, 2, {2.17e-2, 2.27e-2}}}};  // all 3 to 30 m away

void TestFaceNormals(const fs::path& here, const fs::path& twattila_folder, const fs::path& donut) {
  namespace dxbc = twattila::dxbc;
  namespace om = twattila::object_motion;
  const auto cross = [](const Vector& a, const Vector& b) { return Vector{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; };
  const auto dot = [](const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
  const auto unit = [&](Vector a) {
    const double length = std::sqrt(dot(a, a));
    for (double& axis : a) axis /= length;
    return a;
  };
  const std::string utils = ReadText(donut);
  std::string theirs;
  for (const char* function : {"octWrap", "ndirToOctSigned", "octToNdirSigned", "ndirToOctUnorm32", "octToNdirUnorm32"}) {
    const std::string found = FunctionText(utils, function);
    Require(!found.empty(), std::string("Donut's ") + function + " in " + donut.string());
    theirs += found;
  }
  const std::string helper = FunctionText(ReadText(twattila_folder / "dlaa_helper" / "rt_scene.hlsli"), "UnpackFace");
  Require(!helper.empty(), "UnpackFace in the helper's rt_scene.hlsli");
  const auto code_of = [&](const char* file, const std::string& functions, const char* part, const char* target) {
    Includes includes;
    includes.functions = functions;
    includes.kept.reserve(4);
    const std::array<D3D_SHADER_MACRO, 2> macros = {{{part, "1"}, {nullptr, nullptr}}};
    const std::string text = ReadText(here / file);
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> messages;
    const HRESULT result = D3DCompile(text.data(), text.size(), file, macros.data(), &includes, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), messages.GetAddressOf());
    Require(SUCCEEDED(result), std::string(part) + ": " + (messages ? static_cast<const char*>(messages->GetBufferPointer()) : "not compiled"));
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    return std::vector<uint8_t>(bytes, bytes + code->GetBufferSize());
  };

  // The packing back: a million texels, the marks and 0 with them.
  {
    constexpr UINT COUNT = 1u << 20;
    std::vector<uint32_t> texels(COUNT);
    for (uint32_t& texel : texels) texel = (static_cast<uint32_t>(Uniform(0.0, 65534.999)) | (static_cast<uint32_t>(Uniform(0.0, 65534.999)) << 16));
    texels[0] = 0u;
    texels[1] = 0xFFFFFFFFu;
    texels[2] = 0xFFFFFFFEu;
    texels[3] = 0xFFFE7FFFu;  // the campaign's sea: upright
    ComPtr<ID3D11Buffer> input, output, read;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11UnorderedAccessView> written;
    ComPtr<ID3D11ComputeShader> shader;
    const auto code = code_of("face_normal.hlsl", theirs + helper, "UNPACK_CS", "cs_5_0");
    const D3D11_BUFFER_DESC in = {.ByteWidth = COUNT * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
    const D3D11_BUFFER_DESC out = {.ByteWidth = COUNT * 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
    const D3D11_BUFFER_DESC back = {.ByteWidth = COUNT * 32, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data()};
    Require(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())) && SUCCEEDED(device->CreateBuffer(&in, &initial, input.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&out, nullptr, output.GetAddressOf())) && SUCCEEDED(device->CreateBuffer(&back, nullptr, read.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(input.Get(), nullptr, view.GetAddressOf()))
                && SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), nullptr, written.GetAddressOf())), "FN's unpacking");
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, written.GetAddressOf(), nullptr);
    context->Dispatch(COUNT / 64, 1, 1);
    context->ClearState();
    context->CopyResource(read.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "FN's answers");
    const std::span answers(static_cast<const std::array<float, 4>*>(mapped.pData), size_t{COUNT} * 2);
    double worst = 0.0;
    size_t wrong = 0;
    for (size_t at = 0; at < COUNT; ++at) {
      const bool there = texels[at] != 0u && texels[at] < 0xFFFF0000u;
      wrong += ((answers[2 * at][3] != 0.f) != there ? 1u : 0u);
      if (!there) continue;
      for (size_t axis = 0; axis < 3; ++axis) worst = std::max(worst, std::abs(double{answers[2 * at][axis]} - double{answers[(2 * at) + 1][axis]}));
    }
    const bool upright = answers[6][1] > 0.9999f;
    context->Unmap(read.Get(), 0);
    Bar(wrong == 0 && worst <= 1e-6 && upright, std::format("FN  the helper reads a texel as Donut does: {:.2g} apart, {} wrongly there or not, the sea's {}", worst, wrong, (upright ? "upright" : "NOT upright")));
  }

  const auto pixel_shader = [](const std::vector<uint8_t>& code) {
    ComPtr<ID3D11PixelShader> shader;
    Require(!code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "FN: a pixel shader");
    return shader;
  };
  const auto vertex_shader = [](const std::vector<uint8_t>& code) {
    ComPtr<ID3D11VertexShader> shader;
    Require(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "FN: a vertex shader");
    return shader;
  };
  const auto game_vertex_code = code_of("view_depth.hlsl", "", "GAME_VS", "vs_5_0");
  const auto game_vertex = vertex_shader(game_vertex_code);
  constexpr std::string_view HERS_VS = "cbuffer draw : register(b0) { float4 rows[4]; }"
                                       "void main(float3 i : POSITION, out float4 o : SV_Position, out float3 p : OBJECTPOS)"
                                       "{ const float4 w = float4(i, 1.f); o = float4(dot(rows[0], w), dot(rows[1], w), dot(rows[2], w), dot(rows[3], w)); p = i; }";
  ComPtr<ID3DBlob> her_code;
  Require(SUCCEEDED(D3DCompile(HERS_VS.data(), HERS_VS.size(), "hers", nullptr, nullptr, "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, her_code.GetAddressOf(), nullptr)), "FN: her vertex shader");
  ComPtr<ID3D11VertexShader> her_vertex;
  Require(SUCCEEDED(device->CreateVertexShader(her_code->GetBufferPointer(), her_code->GetBufferSize(), nullptr, her_vertex.GetAddressOf())), "FN: her vertex shader");
  enum : size_t { OURS, HERS, DONUT, TURNED, OLD_ROWS };
  struct Way {
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
  };
  const auto patched = pixel_shader(dxbc::AddSurfaceTargets(code_of("view_depth.hlsl", "", "GAME_PS", "ps_5_0"), false));
  const std::array<Way, 5> ways = {{{game_vertex, patched},
                                    {her_vertex, pixel_shader(code_of("face_normal.hlsl", theirs, "HERS_PS", "ps_5_0"))},
                                    {game_vertex, pixel_shader(code_of("face_normal.hlsl", theirs, "DONUT_PS", "ps_5_0"))},
                                    {game_vertex, pixel_shader(code_of("face_normal.hlsl", theirs, "TURNED_PS", "ps_5_0"))},
                                    {game_vertex, patched}}};

  // Equal squares of the picture, a triangle in the middle of each.
  struct Mesh {
    UINT square;
    std::array<double, 2> edges;  // pixels
    UINT step;                    // every how many pixels each way are judged
  };
  constexpr std::array<Mesh, 3> MESHES = {{{12, {1.5, 12.0}, 1}, {60, {12.0, 120.0}, 2}, {240, {120.0, 1200.0}, 3}}};
  constexpr UINT MOST_FACES = (W / 12) * (H / 12);
  struct Target {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Texture2D> read;
  };
  std::array<Target, 2> targets;  // the triangle's number, its normal
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_target;
  ComPtr<ID3D11DepthStencilState> depth_less;
  ComPtr<ID3D11RasterizerState> both_sides;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> vertices, constants, rows_buffer;
  for (Target& target : targets) {
    D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, target.texture.GetAddressOf()))
                && SUCCEEDED(device->CreateRenderTargetView(target.texture.Get(), nullptr, target.target.GetAddressOf())), "FN: a target");
    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, target.read.GetAddressOf())), "FN: a target's copy");
  }
  constexpr D3D11_TEXTURE2D_DESC DEPTH = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  constexpr D3D11_DEPTH_STENCIL_DESC LESS = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS};
  constexpr D3D11_RASTERIZER_DESC BOTH = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  constexpr D3D11_INPUT_ELEMENT_DESC PLACE = {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32_FLOAT};
  constexpr D3D11_BUFFER_DESC VERTICES = {.ByteWidth = MOST_FACES * 36, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_VERTEX_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
  constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  constexpr D3D11_BUFFER_DESC ROWS = {.ByteWidth = sizeof(om::internal::FaceRows), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  Require(SUCCEEDED(device->CreateTexture2D(&DEPTH, nullptr, depth.GetAddressOf())) && SUCCEEDED(device->CreateDepthStencilView(depth.Get(), nullptr, depth_target.GetAddressOf()))
              && SUCCEEDED(device->CreateDepthStencilState(&LESS, depth_less.GetAddressOf())) && SUCCEEDED(device->CreateRasterizerState(&BOTH, both_sides.GetAddressOf()))
              && SUCCEEDED(device->CreateInputLayout(&PLACE, 1, game_vertex_code.data(), game_vertex_code.size(), layout.GetAddressOf()))
              && SUCCEEDED(device->CreateBuffer(&VERTICES, nullptr, vertices.GetAddressOf())) && SUCCEEDED(device->CreateBuffer(&CONSTANTS, nullptr, constants.GetAddressOf()))
              && SUCCEEDED(device->CreateBuffer(&ROWS, nullptr, rows_buffer.GetAddressOf())), "FN's objects");
  // The rows come from the add-on's own code, asked as a draw asks it.
  om::internal::active.store(true);
  om::internal::by_past.store(true);
  om::internal::drawn_depth_format.store(DXGI_FORMAT_R32G32_FLOAT);
  om::internal::state.shaders.drawn_rows = [](ID3D11Buffer*) { return asked_rows; };
  constexpr D3D11_VIEWPORT VIEWPORT = {.Width = W, .Height = H, .MaxDepth = 1.f};
  uint64_t asked = 0;
  const auto rows_of = [&](const Seen& seen) {
    asked_rows = TreeRows(seen.camera);
    context->RSSetViewports(1, &VIEWPORT);
    const auto rows = om::internal::DrawnFaceRows(context.Get(), camera_buffer.Get(), ++asked);
    Require(rows.has_value() && *rows != om::internal::FaceRows{}, "FN: DrawnFaceRows gave no rows");
    return *rows;
  };

  constexpr std::array<const char*, 4> HEIGHTS = {"12 pixels and more", "3 to 12", "1.5 to 3", "under 1.5 (no limit)"};
  constexpr std::array<double, 2> SHAPES = {1.0, 0.05};
  constexpr std::array<std::array<double, 2>, 2> TILTS = {{{0.0, 80.0}, {80.0, 89.99}}};
  // A triangle's pixels share its error, so the 99.9 % hang on how many triangles there are, and 1 : 20 ones cover a twentieth of the pixels.
  constexpr std::array<int, 2> DRAWN_FRAMES = {2, 8};
  size_t same_texel = 0;
  size_t packed_pixels = 0;
  std::array<std::vector<double>, 2> planted;  // TURNED's cosines to the camera, OLD_ROWS' angles
  for (const double metres : DISTANCES) {
    for (size_t band = 0; band < BANDS.size(); ++band) {
      for (size_t shape = 0; shape < SHAPES.size(); ++shape) {
        std::array<std::array<std::vector<double>, HEIGHTS.size()>, 2> angles;  // OURS, HERS
        for (size_t tilts = 0; tilts < TILTS.size(); ++tilts) {
          size_t pixels = 0, missing = 0, away = 0, behind = 0;
          double farthest = 1.0;
          for (int frame = 0; frame < DRAWN_FRAMES[shape]; ++frame) {
            const Pose pose = PoseAt(metres, frame);
            Pose turned_pose = pose;
            turned_pose.yaw -= 0.017453292519943295;
            const auto old_rows = rows_of(See(turned_pose));
            const Seen seen = See(pose);
            const auto rows = rows_of(seen);
            const auto& eye = seen.camera.position;
            const Matrix from_eye = FromEye(seen.uploaded, eye);
            const Matrix inverse = Inverse(from_eye);
            context->UpdateSubresource(constants.Get(), 0, nullptr, seen.uploaded.data(), 0, 0);
            for (size_t mesh = 0; mesh < MESHES.size(); ++mesh) {
              const auto [square, edges, step] = MESHES[mesh];
              const UINT across = W / square;
              const UINT faces = across * (H / square);
              std::vector<std::array<float, 3>> corners;
              std::vector<Vector> normals;
              std::vector<uint8_t> heights;
              corners.reserve(size_t{faces} * 3);
              for (UINT face = 0; face < faces; ++face) {
                const double view_z = std::exp(Uniform(std::log(BANDS[band][0]), std::log(BANDS[band][1])));
                const double ndc_x = (((face % across) + Uniform(0.0, 1.0)) * square / W * 2.0) - 1.0;
                const double ndc_y = 1.0 - (((face / across) + Uniform(0.0, 1.0)) * square / H * 2.0);
                constexpr double SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
                const auto centre = Apply(inverse, {ndc_x * view_z, ndc_y * view_z, (SCALE * view_z) - (SCALE * NEAR_PLANE), view_z});
                const Vector to_camera = unit({-centre[0], -centre[1], -centre[2]});
                const auto any_way = [&] { return Vector{Uniform(-1.0, 1.0), Uniform(-1.0, 1.0), Uniform(-1.0, 1.0)}; };
                const Vector beside = unit(cross(to_camera, any_way()));
                const double tilt = Uniform(TILTS[tilts][0], TILTS[tilts][1]) * 0.017453292519943295;
                Vector plane = {};
                for (size_t axis = 0; axis < 3; ++axis) plane[axis] = (to_camera[axis] * std::cos(tilt)) + (beside[axis] * std::sin(tilt));
                const Vector u = unit(cross(plane, any_way()));
                const Vector v = cross(plane, u);
                const double size = std::exp(Uniform(std::log(edges[0]), std::log(edges[1]))) / (X_SCALE * W / 2.0) * view_z / std::sqrt(3.0);
                const double phase = Uniform(0.0, 6.283185307179586);
                std::array<Vector, 3> held = {};
                std::array<std::array<double, 2>, 3> drawn = {};
                bool ahead = true;
                for (size_t corner = 0; corner < 3; ++corner) {
                  const double angle = phase + (static_cast<double>(corner) * 2.0943951023931953);
                  std::array<float, 3> place = {};
                  for (size_t axis = 0; axis < 3; ++axis) {
                    place[axis] = static_cast<float>(centre[axis] + double{eye[axis]} + (size * ((std::cos(angle) * u[axis]) + (SHAPES[shape] * std::sin(angle) * v[axis]))));
                    held[corner][axis] = double{place[axis]} - double{eye[axis]};
                  }
                  corners.push_back(place);
                  const auto clip = Apply(from_eye, {held[corner][0], held[corner][1], held[corner][2], 1.0});
                  ahead = ahead && clip[3] > NEAR_PLANE;
                  drawn[corner] = {clip[0] / clip[3] * W / 2.0, clip[1] / clip[3] * H / 2.0};
                }
                const auto side = [](const Vector& a, const Vector& b) { return Vector{b[0] - a[0], b[1] - a[1], b[2] - a[2]}; };
                Vector normal = unit(cross(side(held[0], held[1]), side(held[0], held[2])));
                if (dot(normal, held[0]) > 0.0) normal = {-normal[0], -normal[1], -normal[2]};
                normals.push_back(normal);
                double longest = 0.0;
                for (size_t corner = 0; corner < 3; ++corner) {
                  const auto& next = drawn[(corner + 1) % 3];
                  longest = std::max(longest, std::hypot(next[0] - drawn[corner][0], next[1] - drawn[corner][1]));
                }
                const double height = std::abs(((drawn[1][0] - drawn[0][0]) * (drawn[2][1] - drawn[0][1])) - ((drawn[2][0] - drawn[0][0]) * (drawn[1][1] - drawn[0][1]))) / longest;
                heights.push_back(static_cast<uint8_t>(!ahead ? 4u : ((height >= 12.0) ? 0u : ((height >= 3.0) ? 1u : ((height >= 1.5) ? 2u : 3u)))));
              }
              D3D11_MAPPED_SUBRESOURCE filled = {};
              Require(SUCCEEDED(context->Map(vertices.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &filled)), "FN: the corners");
              std::memcpy(filled.pData, corners.data(), corners.size() * 12);
              context->Unmap(vertices.Get(), 0);
              std::vector<uint32_t> our_texels;
              for (size_t index = 0; index < ways.size(); ++index) {
                // The controls and Donut's packing at one mesh and frame of each cell.
                if (index >= DONUT && (mesh != 1 || frame != 0 || tilts != 0)) continue;
                constexpr std::array<float, 4> NONE = {};
                constexpr UINT STRIDE = 12;
                constexpr UINT OFFSET = 0;
                for (const Target& target : targets) context->ClearRenderTargetView(target.target.Get(), NONE.data());
                context->ClearDepthStencilView(depth_target.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
                context->UpdateSubresource(rows_buffer.Get(), 0, nullptr, (index == OLD_ROWS ? old_rows : rows).data(), 0, 0);
                std::array<ID3D11RenderTargetView*, 8> bound = {targets[0].target.Get()};
                bound[dxbc::FACE_TARGET] = targets[1].target.Get();
                context->IASetInputLayout(layout.Get());
                context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
                context->VSSetShader(ways[index].vertex.Get(), nullptr, 0);
                context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
                context->PSSetShader(ways[index].pixel.Get(), nullptr, 0);
                context->PSSetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, rows_buffer.GetAddressOf());
                context->RSSetState(both_sides.Get());
                context->RSSetViewports(1, &VIEWPORT);
                context->OMSetDepthStencilState(depth_less.Get(), 0);
                context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth_target.Get());
                context->Draw(faces * 3, 0);
                context->ClearState();
                std::array<D3D11_MAPPED_SUBRESOURCE, 2> mapped = {};
                for (size_t target = 0; target < targets.size(); ++target) {
                  context->CopyResource(targets[target].read.Get(), targets[target].texture.Get());
                  Require(SUCCEEDED(context->Map(targets[target].read.Get(), 0, D3D11_MAP_READ, 0, &mapped[target])), "FN: a picture");
                }
                const auto texel = [&](size_t target, UINT x, UINT y) {
                  return reinterpret_cast<const uint32_t*>(static_cast<const std::byte*>(mapped[target].pData) + (size_t{y} * mapped[target].RowPitch))[x];
                };
                size_t at = 0;
                for (UINT y = 0; y < H; y += step) {
                  for (UINT x = 0; x < W; x += step) {
                    const uint32_t number = texel(0, x, y);
                    if (number == 0 || heights[number - 1] == 4u) continue;
                    const uint32_t packed = texel(1, x, y);
                    if (index == OURS && mesh == 1 && frame == 0 && tilts == 0) our_texels.push_back(packed);
                    if (index == DONUT) {
                      same_texel += (at < our_texels.size() && our_texels[at++] == packed ? 1u : 0u);
                      ++packed_pixels;
                      continue;
                    }
                    if (index == OURS) {
                      ++pixels;
                      missing += (packed == 0u ? 1u : 0u);
                    }
                    if (packed == 0u) continue;
                    const double px = (std::min(double(packed & 0xFFFFu) / 65534.0, 1.0) * 2.0) - 1.0;
                    const double py = (std::min(double(packed >> 16) / 65534.0, 1.0) * 2.0) - 1.0;
                    Vector got = {px, py, 1.0 - std::abs(px) - std::abs(py)};
                    if (got[2] < 0.0) {
                      got[0] = (1.0 - std::abs(py)) * (px >= 0.0 ? 1.0 : -1.0);
                      got[1] = (1.0 - std::abs(px)) * (py >= 0.0 ? 1.0 : -1.0);
                    }
                    got = unit(got);
                    const Vector& truth = normals[number - 1];
                    const Vector apart = cross(got, truth);
                    const double angle = std::atan2(std::sqrt(dot(apart, apart)), dot(got, truth));
                    if (index == OLD_ROWS) {
                      planted[1].push_back(angle);
                    } else if (index != TURNED && tilts == 0) {
                      angles[index][heights[number - 1]].push_back(angle);
                    }
                    if (index != OURS && index != TURNED) continue;
                    const auto far_point = Apply(inverse, {((x + 0.5) / W * 2.0) - 1.0, 1.0 - ((y + 0.5) / H * 2.0), 0.5, 1.0});
                    const double cosine = -dot(got, unit({far_point[0] / far_point[3], far_point[1] / far_point[3], far_point[2] / far_point[3]}));
                    if (index == TURNED) {
                      planted[0].push_back(cosine);
                      continue;
                    }
                    away += (cosine <= 0.0 ? 1u : 0u);
                    behind += (cosine <= -1e-3 ? 1u : 0u);
                    farthest = std::min(farthest, cosine);
                  }
                }
                for (const Target& target : targets) context->Unmap(target.read.Get(), 0);
              }
            }
          }
          const std::string where = std::format("{:4.0f} m from the origin, {:.0f} to {:.0f} m away, {}, tilt to {:.2f}", metres, BANDS[band][0], BANDS[band][1],
                                                (shape == 0 ? "equal-sided" : "1 : 20"), TILTS[tilts][1]);
          Bar(pixels > 100000 && behind == 0 && double(away) <= 1e-3 * double(pixels) && double(missing) <= 1e-4 * double(pixels),
              std::format("FN  it looks to the camera, {}: of {} pixels {} turned away, {} further than 1e-3 (farthest cosine {:.2g}), {} without a normal", where, pixels, away, behind, farthest, missing));
        }
        for (size_t height = 0; height < HEIGHTS.size(); ++height) {
          auto& ours = angles[OURS][height];
          if (ours.size() < 2000) {
            std::printf("       FN %4.0f m, %.0f to %.0f m away, %s, height %s: %zu pixels, not judged\n", metres, BANDS[band][0], BANDS[band][1], (shape == 0 ? "equal-sided" : "1 : 20"), HEIGHTS[height], ours.size());
            Bar(height == 3, "FN  a cell without pixels");
            continue;
          }
          const size_t count = ours.size();
          const double got = Quantile(&ours, 0.999);
          const double hers = Quantile(&angles[HERS][height], 0.999);
          const std::string text = std::format("{:4.0f} m, {:.0f} to {:.0f} m away, {}, height {}: {:.2e} rad ({} pixels; RTXDI's line on the map's places {:.2e})", metres, BANDS[band][0], BANDS[band][1],
                                               (shape == 0 ? "equal-sided" : "1 : 20"), HEIGHTS[height], got, count, hers);
          const auto miss = std::ranges::find_if(FACE_MISSES, [&](const FaceMiss& cell) { return band == 0 && cell.metres == metres && cell.height == height; });
          if (height == 3) {
            std::printf("       FN %s\n", text.c_str());
          } else if (miss != FACE_MISSES.end()) {
            Bar(got <= 1.25 * miss->predicted[shape] && got <= hers, std::format("FN  {}, a named MISS of its limit, predicted {:.2e}", text, miss->predicted[shape]));
          } else {
            const double limit = (height == 2 || (height == 0 && metres == 1000.0) ? 1e-2 : 2e-3);
            Bar(got <= limit, std::format("FN  {}, limit {:.0e}", text, limit));
          }
        }
      }
    }
  }
  Bar(packed_pixels > 1000000 && double(same_texel) >= 0.999 * double(packed_pixels), std::format("FN  packed as Donut packs it: the same texel at {} of {} pixels", same_texel, packed_pixels));
  Bar(Quantile(&planted[0], 0.5) < -0.1, std::format("PLANTED FN the cross product turned looks away: middle cosine {:.2f}", Quantile(&planted[0], 0.5)));
  Bar(Quantile(&planted[1], 0.5) > 1e-2, std::format("PLANTED FN the rows of a camera one degree on miss: middle angle {:.2e} rad", Quantile(&planted[1], 0.5)));
  om::internal::active.store(false);
}

// functions.hlsl's records.
struct Fed {
  std::array<uint32_t, 2> pixel;
  float view_z;
  std::array<float, 3> motion;
  std::array<float, 3> place;
  std::array<float, 3> kept;
  std::array<float, 3> translation;
};
struct Answer {
  std::array<uint32_t, 2> last;
  uint32_t on_picture;
  std::array<float, 3> global_place;
  std::array<float, 3> eye_place;
  std::array<float, 3> kept_now;
};
struct EyeBlock {
  std::array<float, 4> eye;
  std::array<float, 4> history_step;
  std::array<float, 4> trace_step;
  std::array<float, 4> jitter;
  std::array<float, 4> last_jitter;
  std::array<uint32_t, 4> size;
};

template <typename Block>
std::vector<Answer> RunFunctions(ID3D11ComputeShader* shader, const Block& block, const std::vector<Fed>& fed) {
  const auto buffer = [](UINT bytes, UINT stride, UINT bind, const void* data, D3D11_USAGE usage) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = usage, .BindFlags = bind,
                                    .CPUAccessFlags = (usage == D3D11_USAGE_STAGING) ? static_cast<UINT>(D3D11_CPU_ACCESS_READ) : 0u,
                                    .MiscFlags = (stride != 0) ? static_cast<UINT>(D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) : 0u, .StructureByteStride = stride};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> made;
    Require(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &initial : nullptr), made.GetAddressOf())), "a buffer");
    return made;
  };
  const auto count = static_cast<UINT>(fed.size());
  const auto constants = buffer(sizeof(block), 0, D3D11_BIND_CONSTANT_BUFFER, &block, D3D11_USAGE_DEFAULT);
  const auto input = buffer(count * sizeof(Fed), sizeof(Fed), D3D11_BIND_SHADER_RESOURCE, fed.data(), D3D11_USAGE_DEFAULT);
  const auto output = buffer(count * sizeof(Answer), sizeof(Answer), D3D11_BIND_UNORDERED_ACCESS, nullptr, D3D11_USAGE_DEFAULT);
  const auto read = buffer(count * sizeof(Answer), 0, 0, nullptr, D3D11_USAGE_STAGING);
  ComPtr<ID3D11ShaderResourceView> input_view;
  ComPtr<ID3D11UnorderedAccessView> output_view;
  Require(SUCCEEDED(device->CreateShaderResourceView(input.Get(), nullptr, input_view.GetAddressOf()))
              && SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), nullptr, output_view.GetAddressOf())), "views");
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->CSSetShaderResources(0, 1, input_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
  context->Dispatch((count + 63) / 64, 1, 1);
  context->ClearState();
  context->CopyResource(read.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the answers");
  std::vector<Answer> answers(count);
  std::memcpy(answers.data(), mapped.pData, answers.size() * sizeof(Answer));
  context->Unmap(read.Get(), 0);
  return answers;
}

// rt_jitter of a frame: xy its pixels, zw what JitterCamera's float32 sum moved the rows' translation beyond it, from its own eye.
std::array<float, 4> JitterWords(const Seen& seen, bool with_rest) {
  const Matrix drawn = FromEye(seen.uploaded, seen.camera.position);
  const Matrix meant = FromEye(seen.camera.view_projection, seen.camera.position);
  std::array<float, 4> words = {static_cast<float>(seen.jitter[0]), static_cast<float>(seen.jitter[1])};
  if (with_rest) {
    words[2] = static_cast<float>((drawn[3] - meant[3] - (seen.camera.jitter_clip[0] * meant[15])) * W * 0.5);
    words[3] = static_cast<float>((drawn[7] - meant[7] - (seen.camera.jitter_clip[1] * meant[15])) * H * -0.5);
  }
  return words;
}

void TestFunctions(const std::string& name, ID3D11ComputeShader* shader) {
  constexpr size_t SAMPLES = 60000;
  constexpr int PAIRS = 10;
  bool rest_missed = false;
  for (const double metres : DISTANCES) {
    for (size_t band = 0; band < BANDS.size(); ++band) {
      std::array<size_t, 3> right = {};  // whole, without the rest, without the jitter
      size_t inside = 0;
      std::vector<double> kept_before, kept_after, no_step;
      double move_error = 0;
      double move_uploaded = 0;
      size_t rounded_once = 0;
      size_t stepped_apart = 0;
      size_t rows = 0;
      for (int pair = 0; pair < PAIRS; ++pair) {
        const Seen before = See(PoseAt(metres, pair));
        const Seen now = See(PoseAt(metres, pair + 1));
        const auto& eye = now.camera.position;
        const auto& last_eye = before.camera.position;
        const Matrix seen_now = FromEye(now.uploaded, eye);
        const Matrix plain_now = FromEye(now.camera.view_projection, eye);
        const Matrix plain_before = FromEye(before.camera.view_projection, eye);
        const Matrix seen_before = FromEye(before.uploaded, eye);
        const Matrix inverse = Inverse(seen_now);
        EyeBlock block = {.eye = {eye[0], eye[1], eye[2], 1.f}, .jitter = JitterWords(now, true), .last_jitter = JitterWords(before, true), .size = {W, H, SAMPLES, 0}};
        for (size_t axis = 0; axis < 3; ++axis) block.history_step[axis] = static_cast<float>(double{last_eye[axis]} - double{eye[axis]});
        std::vector<Fed> fed(SAMPLES);
        std::vector<std::array<double, 2>> last_exact(SAMPLES);
        std::vector<Vector> places(SAMPLES);
        const auto pixels = [](const std::array<double, 4>& clip) {
          return std::array<double, 2>{((clip[0] / clip[3] * 0.5) + 0.5) * W, (0.5 - (clip[1] / clip[3] * 0.5)) * H};
        };
        for (size_t at = 0; at < SAMPLES; ++at) {
          Fed& value = fed[at];
          value.pixel = {static_cast<uint32_t>(Uniform(0, W)), static_cast<uint32_t>(Uniform(0, H))};
          const double view_z = std::exp(Uniform(std::log(BANDS[band][0]), std::log(BANDS[band][1])));
          constexpr double SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
          const auto world = Apply(inverse, {((value.pixel[0] + 0.5) / W * 2.0) - 1.0, 1.0 - ((value.pixel[1] + 0.5) / H * 2.0), SCALE - (SCALE * NEAR_PLANE / view_z), 1.0});
          const Vector place = {world[0] / world[3], world[1] / world[3], world[2] / world[3]};
          const std::array<double, 4> point = {place[0], place[1], place[2], 1.0};
          const auto clip_now = Apply(plain_now, point);
          const auto clip_before = Apply(plain_before, point);
          const auto was = pixels(clip_before);
          const auto is = pixels(clip_now);
          value.view_z = static_cast<float>(clip_now[3]);
          value.motion = {static_cast<float>(was[0] - is[0]), static_cast<float>(was[1] - is[1]), static_cast<float>(clip_before[3] - clip_now[3])};
          last_exact[at] = pixels(Apply(seen_before, point));
          places[at] = place;
          for (size_t axis = 0; axis < 3; ++axis) {
            value.place[axis] = static_cast<float>(place[axis]);
            value.kept[axis] = static_cast<float>(place[axis] + double{eye[axis]} - double{last_eye[axis]});
            value.translation[axis] = static_cast<float>(double{eye[axis]} + place[axis]);
          }
        }
        EyeBlock no_rest = block;
        no_rest.jitter = JitterWords(now, false);
        no_rest.last_jitter = JitterWords(before, false);
        EyeBlock no_jitter = block;
        no_jitter.jitter = no_jitter.last_jitter = {};
        const std::array<std::vector<Answer>, 3> answers = {RunFunctions(shader, block, fed), RunFunctions(shader, no_rest, fed), RunFunctions(shader, no_jitter, fed)};
        for (size_t at = 0; at < SAMPLES; ++at) {
          const auto& exact = last_exact[at];
          const bool on_picture = exact[0] >= 0 && exact[1] >= 0 && exact[0] < W && exact[1] < H;
          inside += (on_picture ? 1 : 0);
          for (size_t arm = 0; arm < answers.size() && on_picture; ++arm) {
            const Answer& answer = answers[arm][at];
            right[arm] += (answer.on_picture != 0 && answer.last[0] == static_cast<uint32_t>(exact[0]) && answer.last[1] == static_cast<uint32_t>(exact[1]) ? 1 : 0);
          }
          const Answer& own = answers[0][at];
          double error_before = 0;
          double error_after = 0;
          double error_no_step = 0;
          for (size_t axis = 0; axis < 3; ++axis) {
            const double kept_exact = places[at][axis] + double{eye[axis]} - double{last_eye[axis]};
            error_before = std::max(error_before, std::abs(double{fed[at].kept[axis]} - kept_exact));
            error_after = std::max(error_after, std::abs(double{own.kept_now[axis]} - places[at][axis]));
            error_no_step = std::max(error_no_step, std::abs(double{fed[at].kept[axis]} - places[at][axis]));
            ++rows;
            rounded_once += (own.eye_place[axis] == static_cast<float>(double{fed[at].translation[axis]} - double{eye[axis]}) ? 1 : 0);
            const double global = double{eye[axis]} + double{fed[at].place[axis]};
            rounded_once -= (own.global_place[axis] == static_cast<float>(global) ? 0 : 1);
          }
          kept_before.push_back(error_before);
          kept_after.push_back(error_after);
          no_step.push_back(error_no_step);
        }
        // E8's control: the last pair's instances kept from the eye and moved by each frame's step.
        if (pair == PAIRS - 1) {
          for (size_t at = 0; at < 1000; ++at) {
            for (size_t axis = 0; axis < 3; ++axis) {
              float relative = static_cast<float>(double{fed[at].translation[axis]} - double{eye[axis]});
              float last_at = eye[axis];
              for (int frame = 1; frame <= 100; ++frame) {
                const float next_at = static_cast<float>(PoseAt(metres, PAIRS + frame).eye[axis]);
                relative += static_cast<float>(double{last_at} - double{next_at});
                last_at = next_at;
              }
              stepped_apart += (relative != static_cast<float>(double{fed[at].translation[axis]} - double{last_at}) ? 1 : 0);
            }
          }
        }
        // E7: where last frame's rows put the camera: the point all of rows 0, 1 and 3 take to 0.
        const auto camera_of = [](const Matrix& of) {
          Matrix solve = {of[0], of[1], of[2], of[3], of[4], of[5], of[6], of[7], of[12], of[13], of[14], of[15], 0, 0, 0, 1};
          const auto inverted = Inverse(solve);
          return Vector{inverted[3], inverted[7], inverted[11]};
        };
        const Vector moved = camera_of(Doubles(Floats(FromEye(before.camera.view_projection, eye))));
        const Vector as_sent = camera_of(Doubles(before.camera.view_projection));
        const Pose true_before = PoseAt(metres, pair);
        for (size_t axis = 0; axis < 3; ++axis) {
          // The truth: where the rows as uploaded put it, in doubles (their own float32 places are the game's).
          move_error = std::max(move_error, std::abs(moved[axis] - (as_sent[axis] - double{eye[axis]})));
          move_uploaded = std::max(move_uploaded, std::abs(as_sent[axis] - true_before.eye[axis]));
        }
      }
      const std::string where = std::format("{}, {:4.0f} m, {:.0f} to {:.0f} m", name, metres, BANDS[band][0], BANDS[band][1]);
      const auto share = [&](size_t arm) { return 100.0 * static_cast<double>(right[arm]) / static_cast<double>(inside); };
      Bar(inside > SAMPLES && share(0) >= 99.9, std::format("J1r {}: {:.3f} % of {} (bar 99.9)", where, share(0), inside));
      Bar(share(2) <= 80.0, std::format("CONTROL J1r without the jitter, {}: {:.1f} % (at most 80)", where, share(2)));
      std::printf("       without the float32 rest, %s: %.3f %%\n", where.c_str(), share(1));
      if (metres == 1000.0 && band == 0) {
        rest_missed = share(1) < 99.9;
      }
      const double before_step = Quantile(&kept_before, 0.999);
      const double after_step = Quantile(&kept_after, 0.999);
      // A place's own last bits: the step's sum rounds once more, to the new place's float32 step.
      Bar(after_step <= 1.1 * E1J[band] && after_step <= before_step + (BANDS[band][1] * 0x1p-23), std::format("E5  {}: {:.3g} m, before the step {:.3g} m", where, after_step, before_step));
      Bar(Quantile(&no_step, 0.5) > E1J[1], "CONTROL E5 without the step, " + where);
      Bar(rounded_once == rows, std::format("E8  {}: {} of {} rows and global places rounded once", where, rounded_once, rows));
      const std::string stepped = std::format("kept from the eye and stepped, {}: {} of 3000 differ after 100 frames", where, stepped_apart);
      if (metres == 0.0 || band == 1) {
        Bar(stepped_apart != 0, "CONTROL E8 " + stepped);
      } else {
        std::printf("       %s\n", stepped.c_str());
      }
      if (metres != 0.0) {
        Bar(move_error <= 1e-6, std::format("E7  {}: {:.3g} m (bar 1e-6)", where, move_error));
        Bar(move_uploaded > 1e-6, std::format("CONTROL E7 read from the rows as uploaded, {}: {:.3g} m off the eye", where, move_uploaded));
      }
    }
  }
  Bar(rest_missed, "CONTROL J1r without the float32 rest misses at 1 km, 3 to 30 m, " + name);
  // G0: no eye.
  std::vector<Fed> fed(4096);
  for (Fed& value : fed) {
    for (size_t axis = 0; axis < 3; ++axis) {
      value.place[axis] = (axis == 1 ? -0.f : static_cast<float>(Uniform(-900, 900)));
      value.translation[axis] = value.place[axis];
    }
    value.view_z = 1.f;
  }
  const auto same = [&](const EyeBlock& block) {
    const auto answers = RunFunctions(shader, block, fed);
    size_t equal = 0;
    for (size_t at = 0; at < fed.size(); ++at) {
      equal += (std::memcmp(&answers[at].global_place, &fed[at].place, 12) == 0 && std::memcmp(&answers[at].eye_place, &fed[at].place, 12) == 0 ? 1 : 0);
    }
    return equal;
  };
  Bar(same({.size = {W, H, static_cast<uint32_t>(fed.size()), 0}}) == fed.size(), "G0  " + name + ": without an eye the places keep their bits");
  Bar(same({.eye = {0.f, 0.f, 0.f, 1.f}, .size = {W, H, static_cast<uint32_t>(fed.size()), 0}}) != fed.size(), "CONTROL G0 a sum with an eye of 0 turns a -0, " + name);
}

// both_ways.hlsl's block.
struct WaysBlock {
  std::array<float, 16> previous_view_projection;
  std::array<float, 4> jitter;
  std::array<float, 4> last_jitter;
  std::array<float, 4> jitter_words;
  std::array<uint32_t, 4> size;
};

void TestBothWays(ID3D11ComputeShader* shader) {
  constexpr size_t SAMPLES = 60000;
  constexpr int PAIRS = 6;
  using twattila::dlaa_helper::FrameJitterOf;
  for (const double metres : DISTANCES) {
    for (size_t band = 0; band < BANDS.size(); ++band) {
      std::array<size_t, 2> projected = {};  // in the words, in the matrix
      std::array<size_t, 2> last_pixel = {};
      size_t planted = 0;
      size_t inside = 0;
      double apart = 0;
      for (int pair = 0; pair < PAIRS; ++pair) {
        const Seen before = See(PoseAt(metres, pair));
        const Seen now = See(PoseAt(metres, pair + 1));
        const auto& eye = now.camera.position;
        const Matrix seen_before = FromEye(before.uploaded, eye);
        const Matrix plain_now = FromEye(now.camera.view_projection, eye);
        const Matrix plain_before = FromEye(before.camera.view_projection, eye);
        const Matrix inverse = Inverse(FromEye(now.uploaded, eye));
        const auto jitters = [](const Seen& seen) {
          return std::array{FrameJitterOf(seen.camera.view_projection, JitterWords(seen, true), W, H), FrameJitterOf(seen.uploaded, {}, W, H)};
        };
        const auto now_jitter = jitters(now);
        const auto last_jitter = jitters(before);
        for (size_t axis = 0; axis < 2; ++axis) {
          apart = std::max({apart, double{std::abs(now_jitter[0].whole[axis] - now_jitter[1].whole[axis])}, double{std::abs(last_jitter[0].whole[axis] - last_jitter[1].whole[axis])}});
        }
        std::vector<Fed> fed(SAMPLES);
        std::vector<std::array<double, 2>> exact(SAMPLES);
        const auto pixels = [](const std::array<double, 4>& clip) {
          return std::array<double, 2>{((clip[0] / clip[3] * 0.5) + 0.5) * W, (0.5 - (clip[1] / clip[3] * 0.5)) * H};
        };
        for (size_t at = 0; at < SAMPLES; ++at) {
          Fed& value = fed[at];
          value.pixel = {static_cast<uint32_t>(Uniform(0, W)), static_cast<uint32_t>(Uniform(0, H))};
          const double view_z = std::exp(Uniform(std::log(BANDS[band][0]), std::log(BANDS[band][1])));
          constexpr double SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
          const auto world = Apply(inverse, {((value.pixel[0] + 0.5) / W * 2.0) - 1.0, 1.0 - ((value.pixel[1] + 0.5) / H * 2.0), SCALE - (SCALE * NEAR_PLANE / view_z), 1.0});
          const std::array<double, 4> point = {world[0] / world[3], world[1] / world[3], world[2] / world[3], 1.0};
          const auto clip_now = Apply(plain_now, point);
          const auto clip_before = Apply(plain_before, point);
          value.view_z = static_cast<float>(clip_now[3]);
          value.motion = {static_cast<float>(pixels(clip_before)[0] - pixels(clip_now)[0]), static_cast<float>(pixels(clip_before)[1] - pixels(clip_now)[1]),
                          static_cast<float>(clip_before[3] - clip_now[3])};
          for (size_t axis = 0; axis < 3; ++axis) value.place[axis] = static_cast<float>(point[axis]);
          exact[at] = pixels(Apply(seen_before, point));
        }
        const auto run = [&](size_t way, bool whole_in_projection) {
          const auto& words = (whole_in_projection ? last_jitter[way].whole : std::array<float, 4>{last_jitter[way].words[0], last_jitter[way].words[1]});
          const WaysBlock block = {.previous_view_projection = Floats(way == 0 ? plain_before : seen_before), .jitter = now_jitter[way].whole, .last_jitter = last_jitter[way].whole,
                                   .jitter_words = {now_jitter[way].words[0], now_jitter[way].words[1], words[0], words[1]}, .size = {W, H, SAMPLES, 0}};
          return RunFunctions(shader, block, fed);
        };
        const std::array<std::vector<Answer>, 2> ways = {run(0, false), run(1, false)};
        const std::vector<Answer> fault = run(1, true);
        for (size_t at = 0; at < SAMPLES; ++at) {
          if (exact[at][0] < 0 || exact[at][1] < 0 || exact[at][0] >= W || exact[at][1] >= H) continue;
          ++inside;
          const std::array<double, 2> texel = {std::floor(exact[at][0]), std::floor(exact[at][1])};
          const auto holds = [&](const Answer& answer) { return std::floor(answer.global_place[0]) == texel[0] && std::floor(answer.global_place[1]) == texel[1] ? 1u : 0u; };
          for (size_t way = 0; way < ways.size(); ++way) {
            const Answer& answer = ways[way][at];
            projected[way] += holds(answer);
            last_pixel[way] += (answer.on_picture != 0 && answer.last[0] == texel[0] && answer.last[1] == texel[1]) ? 1 : 0;
          }
          planted += holds(fault[at]);
        }
      }
      const std::string where = std::format("{:4.0f} m, {:.0f} to {:.0f} m", metres, BANDS[band][0], BANDS[band][1]);
      const auto share = [&](size_t count) { return 100.0 * static_cast<double>(count) / static_cast<double>(inside); };
      Bar(inside > SAMPLES && apart <= 2e-3, std::format("JB  {}: the whole jitter's two readings {:.2g} pixel apart (bar 2e-3)", where, apart));
      Bar(share(projected[0]) >= 99.9 && share(projected[1]) >= 99.9, std::format("JB  {}: projected into the right texel, words {:.3f} %, matrix {:.3f} % of {} (bar 99.9)", where, share(projected[0]), share(projected[1]), inside));
      const std::string by_motion = std::format("{}: LastPixel, words {:.3f} %, matrix {:.3f} %", where, share(last_pixel[0]), share(last_pixel[1]));
      if (metres == 0.0) {
        Bar(share(last_pixel[0]) >= 99.9 && share(last_pixel[1]) >= 99.9, "JB  " + by_motion + " (bar 99.9)");
      } else {
        std::printf("       %s\n", by_motion.c_str());
      }
      Bar(share(planted) <= 80.0, std::format("CONTROL JB the whole jitter in the projection, {}: {:.1f} % (at most 80)", where, share(planted)));
    }
  }
}

}  // namespace

int main(int argc, char** argv) try {
  Require(argc >= 3, "tests.exe <this folder> <twattila folder> [require] [<RTXDI's GBufferHelpers.hlsli> [<Donut's utils.hlsli>]]");
  const fs::path here = argv[1];
  const fs::path twattila_folder = argv[2];
  const bool require_tree = argc > 3 && std::string(argv[3]) == "require";
  const auto adapter = tw_test::Adapter();
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  Require(adapter && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                                 context.GetAddressOf())), "no device");
  MakeTextures();
  const bool rows_there = TreeRows(aa::internal::Camera{}).has_value();
  const bool shader_there = fs::exists(twattila_folder / "rt_positions_eye.cs_5_0.hlsl");
  const std::string camera_text = ReadText(twattila_folder / "dlaa_helper" / "rt_camera.hlsli");
  std::string functions;
  bool functions_there = true;
  for (const char* function : {"GlobalPlace", "EyePlace", "LastPixel"}) {
    const std::string found = FunctionText(camera_text, function);
    functions_there = functions_there && !found.empty();
    functions += found;
  }
  std::printf("step P in this tree: UploadedRowsFromEye %s, rt_positions_eye %s, GlobalPlace / EyePlace / LastPixel %s\n", (rows_there ? "yes" : "no"),
              (shader_there ? "yes" : "no"), (functions_there ? "yes" : "no"));
  if (require_tree) {
    Bar(rows_there && shader_there && functions_there, "the tree has step P");
  }
  // The cutting itself: a function the tree has today comes out whole.
  Bar(FunctionText(camera_text, "UnshearedScreen").find("float2(width, height);") != std::string::npos && FunctionText(camera_text, "NotThere").empty(), "a function is cut out of rt_camera.hlsli whole");
  TestPlaces(here, twattila_folder, rows_there && shader_there);
  if (argc > 4) {
    TestViewDepth(here, twattila_folder, argv[4]);
  }
  if (argc > 5) {
    TestFaceNormals(here, twattila_folder, argv[5]);
  }
  TestFunctions("text", Compile(here / "functions.hlsl", "#define EYE_FUNCTIONS 1\n" + ReadText(here / "design_text.hlsl")).Get());
  if (functions_there) {
    TestFunctions("tree", Compile(here / "functions.hlsl", functions).Get());
    TestBothWays(Compile(here / "both_ways.hlsl", FunctionText(camera_text, "ClipOf") + FunctionText(camera_text, "LastPictureShift") + FunctionText(camera_text, "LastPixel")).Get());
  }
  std::printf("EYE PLACES: %s (%d failures)%s\n", (failures == 0 ? "PASS" : "FAILED"), failures,
              (rows_there && shader_there && functions_there ? "" : "; the design's text alone, the tree has no step P yet"));
  return failures == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("EYE PLACES: FAILED, %s\n", error.what());
  return 1;
}
