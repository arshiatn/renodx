// The battle sea's own motion (R-2873: object_motion.hpp MotionKind::SEA, motion_sea.hlsli) through the add-on's own code, 3840 x 2160,
// the game's vertex (0xAB20418F) and pixel shader (0x2BD86A89). Included by tests.cpp.
//   T-SEA  (part "sea") a grid as the game's processor makes it (80 spokes x 164 rings round a middle 172 m before the camera) with made waves
//          and a shore, the camera moved by 0.05, 0.5, 4.5 m or turned by 1 degree in a frame. Truth, in double, at every 331st sea pixel: its
//          resting place from this test's own hit of this frame's triangles (never from what the draw wrote), last frame's place from a walk
//          over all of last frame's triangles; the drawn places are the game's own shader's by stream output.
//          Bars, written down before the first run: at least 99.9 % within 0.05 px; over all pixels no mark left and none of the sea's
//          not known; a camera that stands with a clock that stands: exactly 0; the first frame, a camera cut, another grid: not known
//          and the camera's motion; a second draw behind the first reader: the same bits. CONTROLS, each must fail at 0.05 m: last
//          frame's water by its vertex number, and the form before (last frame's clock alone).
//          COST: the two passes by D3D11 timestamps, a report without a bar.
//   T-SEA, recorded (part "sea_p7", only when named: <the take's folder> <the file to write>) the sea of two recorded frames, for
//          test\tw_game_draws --motion: the take's finished motion, the sea's visible pixels replaced by ours. Bars here: their number within 0.5 % of
//          the judge's; our vertex shader loses no pixel behind the game's depth alone (OCEAN_MAD; CONTROL: the form before, mul and add for
//          the game's mad, loses 4 of 6.7 million in one of P7's frames); CONTROL: the vertex number's form gives the same bits
//          under a camera that stands (so only T-SEA tells them apart).
#pragma once

namespace sea {

static const Row ROW = {"ocean", "vs_4_0", 0xAB20418F, om::MotionKind::SEA};
static const Row BEFORE = {"ocean", "vs_4_0", 0xAB20418F, om::MotionKind::WIND};
constexpr uint32_t SPOKES = 80;
constexpr uint32_t RINGS = 164;
constexpr UINT VERTEX_BYTES = 28;
constexpr double MIDDLE = 171.76;  // metres before the eye
constexpr double PITCH = -0.37240;
constexpr std::array<double, 3> EYE = {-324.06646728515625, 6.5, -530.5001831054688};
constexpr double STEP = 0.016;
constexpr double PIXEL_BAR = 0.05;
constexpr double LEAST_RIGHT = 0.999;
constexpr size_t SAMPLED = 331;

using Double2 = std::array<double, 2>;
using Double3 = std::array<double, 3>;
struct Vertex {
  std::array<float, 3> place;
  std::array<float, 3> rest;
  float share;
};
static_assert(sizeof(Vertex) == VERTEX_BYTES);

// The game's ring table (within 1.2e-4 m of five takes').
static double Radius(uint32_t ring) {
  constexpr std::array<std::pair<uint32_t, double>, 5> STEPS = {{{65, 0.5}, {32, 1.0}, {16, 2.0}, {8, 4.0}, {4, 8.0}}};
  double radius = 0.0;
  uint32_t left = ring;
  for (const auto& [rings, step] : STEPS) {
    const uint32_t taken = std::min(left, rings);
    radius += taken * step;
    left -= taken;
  }
  for (double step = 16.0; left != 0; step *= 2.0) {
    const uint32_t taken = std::min(left, 4u);
    radius += taken * step;
    left -= taken;
  }
  return radius;
}

// The waves at a resting place: whole waves along x and z, over how many metres, how high.
struct Wave {
  Double2 number;
  double length;
  double height;
};
constexpr std::array<Wave, 6> WAVES = {{{{2, 1}, 400, 1.2}, {{1, 0}, 70, 0.8}, {{1, 2}, 70, 0.5}, {{-2, 3}, 70, 0.3}, {{4, 1}, 70, 0.2}, {{-3, 6}, 70, 0.1}}};

static std::vector<Vertex> MakeGrid(const Double2& middle, double time, uint32_t spokes = SPOKES, double calm = 1.0) {
  std::vector<Vertex> vertices;
  for (uint32_t spoke = 0; spoke < spokes; ++spoke) {
    const double angle = 2.0 * std::numbers::pi * spoke / spokes;
    for (uint32_t ring = 0; ring < RINGS; ++ring) {
      const double radius = Radius(ring);
      Vertex vertex = {.share = static_cast<float>(radius <= 200.0 ? 1.0 : (radius > 400.0 ? 0.0 : (600.0 - radius) / 400.0))};
      const std::array<float, 2> rest = {static_cast<float>(middle[0] + (radius * std::sin(angle))), static_cast<float>(middle[1] + (radius * std::cos(angle)))};
      double height = 0.0;
      Double2 push = {};
      for (size_t index = 0; index < WAVES.size(); ++index) {
        const Wave& wave = WAVES[index];
        const Double2 k = {2.0 * std::numbers::pi * wave.number[0] / wave.length, 2.0 * std::numbers::pi * wave.number[1] / wave.length};
        const double size = std::hypot(k[0], k[1]);
        const double phase = (k[0] * rest[0]) + (k[1] * rest[1]) + (std::sqrt(9.81 * size) * time) + static_cast<double>(index);
        height += calm * wave.height * std::sin(phase);
        for (size_t axis = 0; axis < 2; ++axis) push[axis] += calm * wave.height * std::cos(phase) * k[axis] / size;
      }
      vertex.place = {static_cast<float>(rest[0] + (vertex.share * push[0])), static_cast<float>(height), static_cast<float>(rest[1] + (vertex.share * push[1]))};
      vertex.rest = {rest[0], vertex.place[1], rest[1]};
      vertices.push_back(vertex);
    }
  }
  return vertices;
}

static std::vector<uint16_t> MakeIndices(uint32_t spokes) {
  std::vector<uint16_t> indices;
  const auto add = [&](uint32_t a, uint32_t b, uint32_t c) {
    for (const uint32_t index : {a, b, c}) indices.push_back(static_cast<uint16_t>(index));
  };
  for (uint32_t ring = 0; ring + 1 < RINGS; ++ring) {
    for (uint32_t spoke = 0; spoke < spokes; ++spoke) {
      const uint32_t here = (spoke * RINGS) + ring;
      const uint32_t beside = ((spoke + 1) % spokes * RINGS) + ring;
      add(here, here + 1, beside + 1);
      if (ring != 0) add(here, beside + 1, beside);
    }
  }
  return indices;
}

static ComPtr<ID3D11Texture2D> Bed(const void* texels) {
  constexpr UINT SIZE = 1024;
  constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = {1, 0},
                                         .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = SIZE * 4};
  ComPtr<ID3D11Texture2D> bed;
  Require(SUCCEEDED(device->CreateTexture2D(&DESC, &data, bed.GetAddressOf())), "the sea bed");
  return bed;
}

// What the game's draw of the sea has bound: a shore along z, its bed at -10 m up to the eye's x, rising to +5 m over 40 m.
struct Rig {
  std::vector<uint8_t> pixel_code;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11ShaderResourceView> bed;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11RasterizerState> raster;
  ComPtr<ID3D11DepthStencilState> depth;
  struct Mesh {
    ComPtr<ID3D11Buffer> vertices;  // written anew each frame, as the game's
    ComPtr<ID3D11Buffer> indices;
    UINT index_count = 0;
  };
  std::map<uint32_t, Mesh> meshes;  // by spokes

  explicit Rig(const Host& host, const void* sea_constants = nullptr, const void* bed_texels = nullptr) {
    pixel_code = Load(dump_folder + "\\0x2BD86A89.ps_5_0.cso");
    Require(!pixel_code.empty() && SUCCEEDED(device->CreatePixelShader(pixel_code.data(), pixel_code.size(), nullptr, pixel_shader.GetAddressOf())), "the sea's pixel shader");
    constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 3> ELEMENTS = {{{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                   {"POSITION", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                   {"TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}}};
    Require(SUCCEEDED(device->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), host.game_code.data(), host.game_code.size(), layout.GetAddressOf())), "the sea's layout");
    constexpr std::array<float, 8> SHORE = {0.0006f, 1.f / 70.f, 1.f / 800.f, 0.f, -20.f, 25.f, -0.1176f, 0.2398f};
    constants = MakeBuffer(sizeof(SHORE), D3D11_BIND_CONSTANT_BUFFER, (sea_constants != nullptr ? sea_constants : SHORE.data()));
    std::vector<std::array<uint8_t, 4>> texels(size_t{1024} * 1024);
    for (size_t at = 0; at < texels.size(); ++at) {
      const double x = ((static_cast<double>(at % 1024) + 0.5) * 2.0) - 1024.0;
      texels[at][2] = static_cast<uint8_t>(std::lround(255.0 * std::clamp(0.4 + (0.6 * (x - EYE[0]) / 40.0), 0.4, 1.0)));
    }
    Require(SUCCEEDED(device->CreateShaderResourceView(Bed(bed_texels != nullptr ? bed_texels : texels.data()).Get(), nullptr, bed.GetAddressOf())), "the sea bed's view");
    constexpr D3D11_SAMPLER_DESC SAMPLER = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                            .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1};
    constexpr D3D11_RASTERIZER_DESC RASTER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
    constexpr D3D11_DEPTH_STENCIL_DESC DEPTH = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
    Require(SUCCEEDED(device->CreateSamplerState(&SAMPLER, sampler.GetAddressOf())) && SUCCEEDED(device->CreateRasterizerState(&RASTER, raster.GetAddressOf()))
                && SUCCEEDED(device->CreateDepthStencilState(&DEPTH, depth.GetAddressOf())), "the sea's states");
  }

  void Write(const std::vector<Vertex>& vertices, uint32_t spokes, const std::vector<uint16_t>& indices) {
    Mesh& mesh = meshes[spokes];
    if (!mesh.vertices) {
      mesh.vertices = MakeBuffer(static_cast<UINT>(vertices.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, nullptr, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
      mesh.indices = MakeBuffer(static_cast<UINT>(indices.size() * 2), D3D11_BIND_INDEX_BUFFER, indices.data(), D3D11_USAGE_IMMUTABLE);
      mesh.index_count = static_cast<UINT>(indices.size());
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(SUCCEEDED(context->Map(mesh.vertices.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)), "the sea's vertices");
    std::memcpy(mapped.pData, vertices.data(), vertices.size() * sizeof(Vertex));
    context->Unmap(mesh.vertices.Get(), 0);
  }

  void Bind(const Host& host, uint32_t spokes, const std::array<UINT, 2>& render = {WIDTH, HEIGHT}) const {
    const Mesh& mesh = meshes.at(spokes);
    BindGame(host, nullptr, nullptr, depth.Get());
    constexpr UINT STRIDE = VERTEX_BYTES;
    constexpr UINT OFFSET = 0;
    context->IASetInputLayout(layout.Get());
    context->IASetVertexBuffers(0, 1, mesh.vertices.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(mesh.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->VSSetConstantBuffers(1, 1, constants.GetAddressOf());
    context->VSSetShaderResources(0, 1, bed.GetAddressOf());
    context->VSSetSamplers(0, 1, sampler.GetAddressOf());
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->RSSetState(raster.Get());
    const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(render[0]), static_cast<float>(render[1]), 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    om::internal::ForgetKeptSlots();
  }

  // The colour draw with what is bound; `row`: null, the game's alone.
  void Draw(uint32_t spokes, const om::MotionShader* row) const {
    const UINT index_count = meshes.at(spokes).index_count;
    if (row != nullptr) {
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments> command = {
          .cmd_list = &cmd_list, .arguments = {.index_count = index_count, .instance_count = 1}, .callback_data = row};
      bool draw_again = false;
      Require(om::internal::DrawObjectMotion(command, &draw_again), "the sea's draw");
    }
    context->DrawIndexedInstanced(index_count, 1, 0, 0, 0);
  }

  void Follow() const { om::internal::pixel_shaders.shaders[reinterpret_cast<uint64_t>(pixel_shader.Get())] = {.code = pixel_code}; }
};

// The view of the host: where the eye is is said, not taken from the rows; what part of the targets is drawn.
static std::array<float, 3> view_eye = {};
static std::array<UINT, 2> view_render = {WIDTH, HEIGHT};
static bool SeaView(ID3D11Buffer*, om::View* view) {
  MakeView(nullptr, view);
  std::ranges::copy(view_eye, view->constants.eye.begin());
  view->constants.times[2] = static_cast<float>(view_render[0]);
  view->constants.times[3] = static_cast<float>(view_render[1]);
  return true;
}

// P7's projection (near 1, far 52,000) from an eye that looks down onto the sea.
static Matrix SeaCamera(const Double3& eye, double yaw) {
  constexpr double SCALE = 52000.0 / 51999.0;
  const auto axes = Eye{.at = eye, .yaw = yaw, .pitch = PITCH}.Axes();
  Matrix camera = {};
  const auto row = [&](size_t of, const Double3& axis, double scale, double add) {
    for (size_t column = 0; column < 3; ++column) camera[(of * 4) + column] = static_cast<float>(axis[column] * scale);
    camera[(of * 4) + 3] = static_cast<float>(add - (scale * ((axis[0] * eye[0]) + (axis[1] * eye[1]) + (axis[2] * eye[2]))));
  };
  row(0, axes[0], 0.88294804, 0.0);
  row(1, axes[1], 1.5696863, 0.0);
  row(2, axes[2], SCALE, -SCALE);
  row(3, axes[2], 1.0, 0.0);
  return camera;
}

// Where the game's shader puts the vertices (the unit rows: in the world), at the time given.
static std::vector<Double3> DrawnPlaces(const Host& host, const Rig& rig, uint32_t spokes, size_t count, float time) {
  constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 1> POSITION = {{{.SemanticName = "SV_Position", .SemanticIndex = 0, .ComponentCount = 4}}};
  constexpr UINT STRIDE = 16;
  ComPtr<ID3D11GeometryShader> out;
  Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(host.game_code.data(), host.game_code.size(), POSITION.data(), 1, &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                 out.GetAddressOf())), "the game's positions");
  std::array<float, 36 * 4> constants = {};
  for (size_t axis = 0; axis < 4; ++axis) constants[(((9 + axis) * 4) + axis)] = 1.f;
  constants[26 * 4] = time;
  const auto unit_rows = MakeBuffer(sizeof(constants), D3D11_BIND_CONSTANT_BUFFER, constants.data());
  const auto streamed = MakeBuffer(static_cast<UINT>(count * STRIDE), D3D11_BIND_STREAM_OUTPUT);
  om::internal::RestoreBindings(context.Get());
  rig.Bind(host, spokes);
  context->VSSetConstantBuffers(0, 1, unit_rows.GetAddressOf());
  context->PSSetShader(nullptr, nullptr, 0);
  context->GSSetShader(out.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  constexpr UINT START = 0;
  context->SOSetTargets(1, streamed.GetAddressOf(), &START);
  context->Draw(static_cast<UINT>(count), 0);
  context->SOSetTargets(0, nullptr, nullptr);
  context->GSSetShader(nullptr, nullptr, 0);
  const auto bytes = ReadBuffer(streamed.Get(), static_cast<UINT>(count * STRIDE));
  std::vector<Double3> places(count);
  for (size_t at = 0; at < count; ++at) {
    std::array<float, 3> place = {};
    std::memcpy(place.data(), &bytes[at * STRIDE], sizeof(place));
    std::ranges::copy(place, places[at].begin());
  }
  return places;
}

struct Drawn {
  std::vector<Double3> places;
  std::vector<Double2> rests;
  std::vector<uint16_t> indices;
};

static std::array<double, 4> Clip(const Matrix& rows, const Double3& place) {
  std::array<double, 4> clip = {};
  for (size_t row = 0; row < 4; ++row) {
    clip[row] = (double{rows[row * 4]} * place[0]) + (double{rows[(row * 4) + 1]} * place[1]) + (double{rows[(row * 4) + 2]} * place[2]) + double{rows[(row * 4) + 3]};
  }
  return clip;
}

static Double2 Pixel(const Matrix& rows, const Double3& place) {
  const auto clip = Clip(rows, place);
  return {clip[0] / clip[3] * 0.5 * view_render[0], clip[1] / clip[3] * -0.5 * view_render[1]};
}

struct True {
  size_t at = 0;
  bool hit = false;
  Double2 motion = {};
  Double2 camera_motion = {};
  double further = 0.0;  // how much further from the camera it was, m
};

// The true motions of the pixels `sampled` (their number in the target): `jittered` the rows drawn with.
static std::vector<True> Truth(const Drawn& now, const Drawn& then, const Matrix& jittered, std::span<const size_t> sampled) {
  struct Edges {
    std::array<double, 9> inverse;  // of the corners' clip x, y, w, by rows
    size_t first;
  };
  std::vector<Edges> triangles;
  std::vector<std::array<double, 4>> clips;
  for (const auto& place : now.places) clips.push_back(Clip(jittered, place));
  for (size_t first = 0; first < now.indices.size(); first += 3) {
    const auto& a = clips[now.indices[first]];
    const auto& b = clips[now.indices[first + 1]];
    const auto& c = clips[now.indices[first + 2]];
    if (a[3] <= 0.0 && b[3] <= 0.0 && c[3] <= 0.0) continue;
    const std::array<double, 9> m = {a[0], a[1], a[3], b[0], b[1], b[3], c[0], c[1], c[3]};
    const double determinant = (m[0] * ((m[4] * m[8]) - (m[5] * m[7]))) - (m[1] * ((m[3] * m[8]) - (m[5] * m[6]))) + (m[2] * ((m[3] * m[7]) - (m[4] * m[6])));
    if (!(determinant < 0.0)) continue;  // seen from behind
    triangles.push_back({.inverse = {((m[4] * m[8]) - (m[5] * m[7])) / determinant, ((m[2] * m[7]) - (m[1] * m[8])) / determinant, ((m[1] * m[5]) - (m[2] * m[4])) / determinant,
                                     ((m[5] * m[6]) - (m[3] * m[8])) / determinant, ((m[0] * m[8]) - (m[2] * m[6])) / determinant, ((m[2] * m[3]) - (m[0] * m[5])) / determinant,
                                     ((m[3] * m[7]) - (m[4] * m[6])) / determinant, ((m[1] * m[6]) - (m[0] * m[7])) / determinant, ((m[0] * m[4]) - (m[1] * m[3])) / determinant},
                         .first = first});
  }
  std::vector<True> truths;
  for (const size_t at : sampled) {
    True truth = {.at = at};
    const double x = ((static_cast<double>(at % WIDTH) + 0.5) / view_render[0] * 2.0) - 1.0;
    const double y = 1.0 - ((static_cast<double>(at / WIDTH) + 0.5) / view_render[1] * 2.0);
    double nearest = 2.0;
    Double3 here = {};
    Double2 rest = {};
    for (const auto& [inverse, first] : triangles) {
      Double3 weights = {};
      bool inside = true;
      for (size_t corner = 0; corner < 3 && inside; ++corner) {
        weights[corner] = (x * inverse[corner]) + (y * inverse[3 + corner]) + inverse[6 + corner];
        inside = weights[corner] >= 0.0;
      }
      const double sum = weights[0] + weights[1] + weights[2];
      if (!inside || !(sum > 0.0)) continue;
      double z = 0.0;
      double w = 0.0;
      for (size_t corner = 0; corner < 3; ++corner) {
        z += weights[corner] * clips[now.indices[first + corner]][2];
        w += weights[corner] * clips[now.indices[first + corner]][3];
      }
      const double depth = z / w;
      if (depth < 0.0 || depth > 1.0 || depth >= nearest) continue;
      nearest = depth;
      here = {};
      rest = {};
      for (size_t corner = 0; corner < 3; ++corner) {
        const size_t index = now.indices[first + corner];
        for (size_t axis = 0; axis < 3; ++axis) here[axis] += weights[corner] / sum * now.places[index][axis];
        for (size_t axis = 0; axis < 2; ++axis) rest[axis] += weights[corner] / sum * now.rests[index][axis];
      }
    }
    if (nearest <= 1.0) {
      // Last frame's triangle that holds it: the one whose least weight is the largest.
      double best = -1e30;
      Double3 before = {};
      for (size_t first = 0; first < then.indices.size(); first += 3) {
        const auto& a = then.rests[then.indices[first]];
        const auto& b = then.rests[then.indices[first + 1]];
        const auto& c = then.rests[then.indices[first + 2]];
        const Double2 ab = {b[0] - a[0], b[1] - a[1]};
        const Double2 ac = {c[0] - a[0], c[1] - a[1]};
        const Double2 ap = {rest[0] - a[0], rest[1] - a[1]};
        const double area = (ab[0] * ac[1]) - (ab[1] * ac[0]);
        const double to_b = ((ap[0] * ac[1]) - (ap[1] * ac[0])) / area;
        const double to_c = ((ab[0] * ap[1]) - (ab[1] * ap[0])) / area;
        const double least = std::min({1.0 - to_b - to_c, to_b, to_c});
        if (least <= best) continue;
        best = least;
        for (size_t axis = 0; axis < 3; ++axis) {
          before[axis] = ((1.0 - to_b - to_c) * then.places[then.indices[first]][axis]) + (to_b * then.places[then.indices[first + 1]][axis]) + (to_c * then.places[then.indices[first + 2]][axis]);
        }
      }
      const Double2 from = Pixel(camera_now, here);
      const Double2 to = Pixel(camera_before, before);
      const Double2 stood = Pixel(camera_before, here);
      truth.hit = best >= -1e-6;
      truth.motion = {to[0] - from[0], to[1] - from[1]};
      truth.camera_motion = {stood[0] - from[0], stood[1] - from[1]};
      truth.further = Clip(camera_before, before)[3] - Clip(camera_now, here)[3];
    }
    truths.push_back(truth);
  }
  return truths;
}

struct Written {
  std::vector<uint8_t> motion;
  std::vector<uint8_t> depth;
  std::vector<float> view_depth;  // where the target has it
  std::vector<float> further;     // the motion's third channel, likewise
  [[nodiscard]] std::array<float, 2> Motion(size_t at) const {
    std::array<float, 2> value = {};
    std::memcpy(value.data(), &motion[at * 8], 8);
    return value;
  }
  [[nodiscard]] float Depth(size_t at) const {
    float value = 0.f;
    std::memcpy(&value, &depth[at * 4], 4);
    return value;
  }
};

// What a reader gets.
static Written ReadTarget() {
  const auto targets = om::Target(context.Get(), frame_number);
  const auto& objects = om::internal::state.objects;
  Require(targets.drawn_motion && targets.drawn_motion == objects.drawn_motion_srv && targets.drawn_depth == objects.drawn_depth_srv, "the frame's motion");
  Written written;
  if (targets.depth_change) {
    const auto texels = ReadTexture(objects.drawn_motion.Get(), 16);
    written.motion.resize(texels.size() / 2);
    written.further.resize(texels.size() / 16);
    for (size_t at = 0; at < written.further.size(); ++at) {
      std::memcpy(&written.motion[at * 8], &texels[at * 16], 8);
      std::memcpy(&written.further[at], &texels[(at * 16) + 8], 4);
    }
  } else {
    written.motion = ReadTexture(objects.drawn_motion.Get(), 8);
  }
  if (objects.drawn_depth_format != DXGI_FORMAT_R32G32_FLOAT) {
    written.depth = ReadTexture(objects.drawn_depth.Get(), 4);
    return written;
  }
  const auto both = ReadTexture(objects.drawn_depth.Get(), 8);
  written.depth.resize(both.size() / 2);
  written.view_depth.resize(both.size() / 8);
  for (size_t at = 0; at < written.view_depth.size(); ++at) {
    std::memcpy(&written.depth[at * 4], &both[at * 8], 4);
    std::memcpy(&written.view_depth[at], &both[(at * 8) + 4], 4);
  }
  return written;
}

struct Case {
  std::string name;
  Double3 moved = {};
  double turned = 0.0;
  double step = STEP;
  std::array<UINT, 2> render = {WIDTH, HEIGHT};
  bool cut = false;
  bool other_grid = false;  // the second frame's of 72 spokes, and a third's
  bool still = false;
  bool drawn_twice = false;
  bool view_depth = false;  // and its change, as while rays are traced, and something that stands in the picture's corner
};

struct Verdict {
  size_t pixels = 0;
  size_t marks = 0;
  size_t not_known = 0;
  size_t not_zero = 0;
  size_t samples = 0;
  size_t right = 0;
  size_t as_the_camera = 0;
  size_t further_off = 0;  // the change of the view depth, where the target has it
  double further_worst = 0.0;
  double worst = 0.0;
  double camera_worst = 0.0;
  double own = 0.0;  // the median of the water's own motion beside the camera's
  [[nodiscard]] bool Known() const {
    return pixels != 0 && marks == 0 && not_known == 0 && static_cast<double>(right) >= LEAST_RIGHT * static_cast<double>(samples)
           && static_cast<double>(further_off) <= (1.0 - LEAST_RIGHT) * static_cast<double>(samples);
  }
  [[nodiscard]] bool NotKnown() const {
    return pixels != 0 && marks == 0 && not_known == pixels && static_cast<double>(as_the_camera) >= LEAST_RIGHT * static_cast<double>(samples);
  }
  [[nodiscard]] std::string Text() const {
    return std::format("{} sea pixels, {} marks left, {} not known; of {} looked at {:.3f} % within {} px of the truth (worst {:.4f}), {:.3f} % the camera's motion (worst {:.4f}); the water's own part {:.2f} px; the view depth's change off on {} (worst {:.4f} m)",
                       pixels, marks, not_known, samples, 100.0 * static_cast<double>(right) / static_cast<double>(samples), PIXEL_BAR, worst,
                       100.0 * static_cast<double>(as_the_camera) / static_cast<double>(samples), camera_worst, own, further_off, further_worst);
  }
};

static Verdict Judge(const Written& written, const Drawn& now, const Drawn& then) {
  Verdict verdict;
  std::vector<size_t> sampled;
  for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
    const float depth = written.Depth(at);
    if (depth == 0.f) continue;
    if (verdict.pixels++ % SAMPLED == 0) sampled.push_back(at);
    verdict.marks += (std::fabs(depth) > 1.f ? 1u : 0u);
    verdict.not_known += (depth < 0.f ? 1u : 0u);
    verdict.not_zero += (written.Motion(at) != std::array<float, 2>{} ? 1u : 0u);
  }
  Matrix jittered = {};
  std::memcpy(jittered.data(), &camera_uploaded[size_t{9} * 16], sizeof(jittered));
  std::vector<double> own;
  for (const True& truth : Truth(now, then, jittered, sampled)) {
    ++verdict.samples;
    if (!truth.hit) continue;
    const auto motion = written.Motion(truth.at);
    const double off = std::hypot(motion[0] - truth.motion[0], motion[1] - truth.motion[1]);
    const double off_camera = std::hypot(motion[0] - truth.camera_motion[0], motion[1] - truth.camera_motion[1]);
    verdict.right += (off <= PIXEL_BAR ? 1u : 0u);
    verdict.as_the_camera += (off_camera <= PIXEL_BAR ? 1u : 0u);
    verdict.worst = std::max(verdict.worst, off);
    verdict.camera_worst = std::max(verdict.camera_worst, off_camera);
    if (!written.further.empty()) {
      constexpr double FURTHER_BAR = 0.01;  // m
      const double further = std::fabs(written.further[truth.at] - truth.further);
      verdict.further_off += (further <= FURTHER_BAR ? 0u : 1u);
      verdict.further_worst = std::max(verdict.further_worst, further);
    }
    own.push_back(std::hypot(truth.motion[0] - truth.camera_motion[0], truth.motion[1] - truth.camera_motion[1]));
  }
  if (!own.empty()) {
    std::ranges::nth_element(own, own.begin() + static_cast<std::ptrdiff_t>(own.size() / 2));
    verdict.own = own[own.size() / 2];
  }
  return verdict;
}

// The frames of a case, each judged: the first (a frame gap before it), the one after the step and, behind another grid, one more.
static std::vector<Verdict> RunCase(Host* host, const Row& row, const Case& of, std::string* faults) {
  Start(host, row);
  om::internal::make_view.store(&SeaView);
  om::internal::drawn_depth_format.store(of.view_depth ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32_FLOAT);
  om::SetDepthChange(om::DEPTH_CHANGE_RAYS, of.view_depth);
  Rig rig(*host);
  rig.Follow();
  camera_jitters = true;
  view_render = of.render;
  time_now = 100.f;
  std::vector<Verdict> verdicts;
  Drawn before;
  double time = 100.0;
  // The compute stage's own, which a draw and a reader leave as it was.
  ComPtr<ID3D11SamplerState> game_sampler;
  constexpr D3D11_SAMPLER_DESC SAMPLER = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                          .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 1};
  Require(SUCCEEDED(device->CreateSamplerState(&SAMPLER, game_sampler.GetAddressOf())), "a sampler");
  const int frames = (of.other_grid ? 3 : 2);
  for (int frame = 0; frame < frames; ++frame) {
    const bool first = frame == 0;
    const Double3 eye = (first ? Double3{EYE[0] - of.moved[0], EYE[1] - of.moved[1], EYE[2] - of.moved[2]} : EYE);
    const double yaw = (first ? -of.turned : 0.0);
    const uint32_t spokes = (of.other_grid && !first ? 72 : SPOKES);
    if (first) {
      camera_now = SeaCamera({eye[0] - 0.1, eye[1], eye[2]}, yaw);
    } else {
      time += of.step;
    }
    cut_told = of.cut && !first;
    camera_cut = false;
    BeginFrame(SeaCamera(eye, yaw), 0.f);
    if (!first) time_before = time_now;
    time_now = static_cast<float>(time);
    if (first) time_before = time_now;
    UploadCamera(camera_now, time_now);
    std::ranges::transform(eye, view_eye.begin(), [](double value) { return static_cast<float>(value); });
    const auto grid = MakeGrid({eye[0] + (MIDDLE * std::sin(yaw)), eye[2] + (MIDDLE * std::cos(yaw))}, time, spokes);
    const auto indices = MakeIndices(spokes);
    rig.Write(grid, spokes, indices);
    Drawn now = {.places = DrawnPlaces(*host, rig, spokes, grid.size(), time_now), .indices = indices};
    for (const Vertex& vertex : grid) now.rests.push_back({vertex.rest[0], vertex.rest[2]});
    if (first) before = now;
    om::ClearMotionTargets();
    context->CSSetSamplers(0, 1, game_sampler.GetAddressOf());
    rig.Bind(*host, spokes, of.render);
    rig.Draw(spokes, host->rows.data());
    // What stands (dxbc.hpp STANDING_WORD: below the sea's marks) and its view depth: handed on to the bit.
    constexpr UINT STANDS = 64;
    const std::array<uint32_t, 2> standing = {std::bit_cast<uint32_t>(0.95f) | twattila::dxbc::STANDING_WORD, std::bit_cast<uint32_t>(20.f)};
    if (of.view_depth) {
      om::internal::RestoreBindings(context.Get());
      const std::vector<std::array<uint32_t, 2>> corner(size_t{STANDS} * STANDS, standing);
      constexpr D3D11_BOX CORNER = {.left = 0, .top = 0, .front = 0, .right = STANDS, .bottom = STANDS, .back = 1};
      context->UpdateSubresource(om::internal::state.objects.drawn_depth.Get(), 0, &CORNER, corner.data(), STANDS * 8, 0);
    }
    Written written = ReadTarget();
    if (of.view_depth) {
      size_t lost = 0;
      size_t without = 0;
      for (size_t at = 0; at < written.view_depth.size(); ++at) {
        if (at / WIDTH < STANDS && at % WIDTH < STANDS) {
          lost += (std::bit_cast<uint32_t>(written.Depth(at)) != standing[0] || std::bit_cast<uint32_t>(written.view_depth[at]) != standing[1] ? 1u : 0u);
          std::memset(&written.depth[at * 4], 0, 4);  // no sea: not judged with it
        } else if (written.Depth(at) != 0.f) {
          without += (written.view_depth[at] < 1.f ? 1u : 0u);  // nearer than the near plane: the word in its place
        }
      }
      if (lost + without != 0) *faults += std::format(" {} standing pixels changed, {} of the sea without their view depth;", lost, without);
    }
    if (of.drawn_twice && !first) {
      rig.Bind(*host, spokes, of.render);
      rig.Draw(spokes, host->rows.data());
      const Written again = ReadTarget();
      if (again.motion != written.motion || again.depth != written.depth) *faults += " a second draw behind the first reader has other motions;";
      const Written third = ReadTarget();
      if (third.motion != written.motion || third.depth != written.depth) *faults += " a second reader has other motions;";
    }
    ComPtr<ID3D11SamplerState> left_sampler;
    context->CSGetSamplers(0, 1, left_sampler.GetAddressOf());
    ComPtr<ID3D11ComputeShader> left_shader;
    context->CSGetShader(left_shader.GetAddressOf(), nullptr, nullptr);
    if (left_sampler != game_sampler || left_shader) *faults += " the compute stage is not as it was;";
    verdicts.push_back(Judge(written, now, before));
    before = std::move(now);
    EndFrame();
  }
  camera_jitters = false;
  cut_told = false;
  view_render = {WIDTH, HEIGHT};
  om::internal::drawn_depth_format.store(DXGI_FORMAT_R32_FLOAT);
  om::SetDepthChange(om::DEPTH_CHANGE_RAYS, false);
  return verdicts;
}

static void Cost(Host* host) {
  Start(host, ROW);
  om::internal::make_view.store(&SeaView);
  Rig rig(*host);
  rig.Follow();
  camera_now = SeaCamera(EYE, 0.0);
  std::ranges::transform(EYE, view_eye.begin(), [](double value) { return static_cast<float>(value); });
  const auto indices = MakeIndices(SPOKES);
  constexpr D3D11_QUERY_DESC DISJOINT = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  constexpr D3D11_QUERY_DESC STAMP = {.Query = D3D11_QUERY_TIMESTAMP};
  ComPtr<ID3D11Query> disjoint;
  Require(SUCCEEDED(device->CreateQuery(&DISJOINT, disjoint.GetAddressOf())), "a query");
  std::array<ComPtr<ID3D11Query>, 4> stamps;
  for (auto& stamp : stamps) Require(SUCCEEDED(device->CreateQuery(&STAMP, stamp.GetAddressOf())), "a query");
  std::array<std::vector<double>, 2> times;
  for (int frame = 0; frame < 8 + 41; ++frame) {
    BeginFrame(SeaCamera(EYE, 0.0), static_cast<float>(STEP));
    rig.Write(MakeGrid({EYE[0], EYE[2] + MIDDLE}, time_now), SPOKES, indices);
    om::ClearMotionTargets();
    rig.Bind(*host, SPOKES);
    context->Begin(disjoint.Get());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments> command = {
        .cmd_list = &cmd_list, .arguments = {.index_count = static_cast<uint32_t>(indices.size()), .instance_count = 1}, .callback_data = host->rows.data()};
    bool draw_again = false;
    context->End(stamps[0].Get());
    Require(om::internal::DrawObjectMotion(command, &draw_again), "the sea's draw");
    context->End(stamps[1].Get());
    context->DrawIndexedInstanced(static_cast<UINT>(indices.size()), 1, 0, 0, 0);
    context->End(stamps[2].Get());
    om::Target(context.Get(), frame_number);
    context->End(stamps[3].Get());
    context->End(disjoint.Get());
    EndFrame();
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) == S_FALSE) {}
    std::array<UINT64, 4> read = {};
    for (size_t at = 0; at < stamps.size(); ++at) {
      while (context->GetData(stamps[at].Get(), &read[at], sizeof(read[at]), 0) == S_FALSE) {}
    }
    if (frame < 8 || clock.Disjoint || clock.Frequency == 0) continue;
    for (size_t pass = 0; pass < times.size(); ++pass) times[pass].push_back(1e3 * static_cast<double>(read[(pass * 2) + 1] - read[pass * 2]) / static_cast<double>(clock.Frequency));
  }
  Check(!times[0].empty(), "COST the sea's passes, a report (no bar)", [&] {
    std::string text;
    for (size_t pass = 0; pass < times.size(); ++pass) {
      std::ranges::sort(times[pass]);
      text += std::format("{} median {:.4f} ms (min {:.4f}, max {:.4f}){}", (pass == 0 ? "the vertices' copy and places" : "the pixels at 3840 x 2160"), times[pass][times[pass].size() / 2],
                          times[pass].front(), times[pass].back(), (pass == 0 ? "; " : ""));
    }
    return text;
  }());
}

// By the vertex number: last frame's places under this frame's resting places.
static std::vector<Change> ByNumber() {
  return {{"  return places[vertex * 2u + 1u].xy - motion_eye.xz;", "  return sea_now[vertex * 2u + 1u].xy - motion_eye.xz;"}};
}

static void Test() {
  Host host = MakeHost(ROW, true, true);
  const std::array<Case, 10> cases = {{{.name = "the camera and the clock stand", .step = 0.0, .still = true},
                                      {.name = "the camera stands, the waves move"},
                                      {.name = "0.05 m a frame", .moved = {0.03, 0.0, 0.04}},
                                      {.name = "0.5 m a frame, drawn twice", .moved = {0.3, 0.0, 0.4}, .drawn_twice = true},
                                      {.name = "4.5 m a frame", .moved = {2.7, 0.0, 3.6}},
                                      {.name = "1 degree a frame", .turned = std::numbers::pi / 180.0},
                                      {.name = "0.5 m a frame at half the size", .moved = {0.3, 0.0, 0.4}, .render = {WIDTH / 2, HEIGHT / 2}},
                                      {.name = "a camera cut", .moved = {0.3, 0.0, 0.4}, .cut = true},
                                      {.name = "another grid", .moved = {0.3, 0.0, 0.4}, .other_grid = true},
                                       {.name = "0.5 m a frame, the view depth beside the depth", .moved = {0.3, 0.0, 0.4}, .view_depth = true}}};
  for (const Case& of : cases) {
    std::string faults;
    const auto verdicts = RunCase(&host, ROW, of, &faults);
    Check(verdicts[0].NotKnown(), "T-SEA " + of.name + ": the first frame is not known", verdicts[0].Text());
    if (of.cut || of.other_grid) {
      Check(verdicts[1].NotKnown() && faults.empty(), "T-SEA " + of.name + ": not known", verdicts[1].Text() + faults);
      if (of.other_grid) Check(verdicts[2].Known(), "T-SEA " + of.name + ": known a frame later", verdicts[2].Text());
      continue;
    }
    Check(verdicts[1].Known() && (!of.still || verdicts[1].not_zero == 0) && faults.empty(), "T-SEA " + of.name,
          verdicts[1].Text() + (of.still ? std::format("; {} not exactly 0", verdicts[1].not_zero) : "") + faults);
  }
  const Case slowest = {.name = "0.05 m a frame", .moved = {0.03, 0.0, 0.04}};
  std::string faults;
  Host by_number = MakeHost(ROW, true, true, ByNumber());
  const Verdict numbered = RunCase(&by_number, ROW, slowest, &faults)[1];
  Check(!numbered.Known(), "CONTROL T-SEA the water by its vertex number must fail at 0.05 m", numbered.Text());
  Host before = MakeHost(BEFORE, true, true);
  const Verdict today = RunCase(&before, BEFORE, slowest, &faults)[1];
  Check(!today.Known(), "CONTROL T-SEA last frame's clock alone (the form before) must fail at 0.05 m", today.Text());
  // The water's own part of the change left out, the camera's kept.
  Host flat = MakeHost(ROW, true, true, {{"    precise const float further = previous.w - current.w;", "    precise const float further = MotionClip(motion_previous, now).w - current.w;"}});
  const Verdict without = RunCase(&flat, ROW, cases.back(), &faults)[1];
  Check(!without.Known() && without.as_the_camera < without.samples && without.right >= LEAST_RIGHT * static_cast<double>(without.samples),
        "CONTROL T-SEA the camera's own change of the view depth for the water's must fail by that alone", without.Text());
  Cost(&host);
}

// A recorded frame's camera (its b0) and time.
static void BeginTaken(const std::array<float, 36 * 4>& constants, bool first) {
  // The rows less their jitter, as the host has them.
  const auto row = [&](size_t number, size_t column) { return double{constants[((9 + number) * 4) + column]}; };
  const auto dot = [&](size_t a, size_t b) { return (row(a, 0) * row(b, 0)) + (row(a, 1) * row(b, 1)) + (row(a, 2) * row(b, 2)); };
  const Double2 jitter = {dot(0, 3) / dot(3, 3), dot(1, 3) / dot(3, 3)};
  Matrix camera = {};
  for (size_t number = 0; number < 4; ++number) {
    for (size_t column = 0; column < 4; ++column) camera[(number * 4) + column] = static_cast<float>(row(number, column) - (number < 2 ? jitter[number] * row(3, column) : 0.0));
  }
  BeginFrame(camera, 0.f);
  time_before = (first ? constants[26 * 4] : time_now);
  time_now = constants[26 * 4];
  camera_jitter = {static_cast<float>(jitter[0]), static_cast<float>(jitter[1])};
  std::copy_n(constants.begin(), 3, view_eye.begin());
  context->UpdateSubresource(camera_constants.Get(), 0, nullptr, constants.data(), 0, 0);
}

// The recorded sea (see above).
static void TestTake() {
  Require(!control_header.empty(), "sea_p7 needs the take's folder and the file to write");
  const std::string& take = rope_folder;
  const auto blob = [&](int frame, const char* name) {
    auto bytes = Load(take + "\\frame_" + std::to_string(frame) + "\\blobs\\" + name);
    Require(!bytes.empty(), name);
    return bytes;
  };
  struct Take {
    const char* name;
    std::array<int, 2> frames;
    std::array<const char*, 2> vertices;
    std::array<const char*, 2> cameras;
    const char* sea_constants;
    const char* bed;
    const char* motion;
    const char* depth;
    double judged;  // the judge's count of its sea
  };
  constexpr std::array<Take, 2> TAKES = {{{.name = "P7, a naval battle",
                                           .frames = {29904, 29905},
                                           .vertices = {"525b76b10c0f10e1_367360.bin", "52b8a0c88c6c6fc0_367360.bin"},
                                           .cameras = {"3b00fe857a6f3e08_576.bin", "271d544c303b16eb_576.bin"},
                                           .sea_constants = "86ed28bdb83e1d61_32.bin",
                                           .bed = "a585225e20e2abbe_4194304.bin",
                                           .motion = "bfca869be5f5c73c_132710400.bin",
                                           .depth = "a61ca1631b9ab8f1_33177600.bin",
                                           .judged = 6584473.0},
                                          {.name = "P2, a coast",
                                           .frames = {28756, 28757},
                                           .vertices = {"f0ede061bd3c2a63_367360.bin", "dc2045194f770c20_367360.bin"},
                                           .cameras = {"8a44913103cbc4cd_576.bin", "a338ab7be33f09e4_576.bin"},
                                           .sea_constants = "9dffd3cdf93745c7_32.bin",
                                           .bed = "36a4a664bc4e5fcd_4194304.bin",
                                           .motion = "455d41af06fcde39_132710400.bin",
                                           .depth = "7f0eab8f57c3f879_33177600.bin",
                                           .judged = 308566.0}}};
  const auto of = std::ranges::find_if(TAKES, [&](const Take& known) { return std::filesystem::exists(take + "\\frame_" + std::to_string(known.frames[1])); });
  Require(of != TAKES.end(), "none of the known takes");
  const auto sea_constants = blob(of->frames[1], of->sea_constants);
  const auto bed = blob(of->frames[1], of->bed);
  const auto index_bytes = blob(of->frames[1], "dc04d3fd3f313373_156000.bin");
  std::vector<uint16_t> indices(index_bytes.size() / 2);
  std::memcpy(indices.data(), index_bytes.data(), index_bytes.size());
  std::array<std::vector<size_t>, 2> lost;  // by frame, of the last run: the pixels our vertex shader lost behind the depth alone
  const auto run = [&](const Row& form, std::vector<Change> changes) {
    lost = {};
    Host host = MakeHost(form, true, true, std::move(changes));
    Start(&host, form);
    om::internal::make_view.store(&SeaView);
    Rig rig(host, sea_constants.data(), bed.data());
    rig.Follow();
    Written written;
    for (size_t at = 0; at < of->frames.size(); ++at) {
      const auto vertex_bytes = blob(of->frames[at], of->vertices[at]);
      std::vector<Vertex> vertices(vertex_bytes.size() / sizeof(Vertex));
      std::memcpy(vertices.data(), vertex_bytes.data(), vertex_bytes.size());
      const auto camera_bytes = blob(of->frames[at], of->cameras[at]);
      std::array<float, 36 * 4> constants = {};
      Require(camera_bytes.size() == sizeof(constants), "the camera's constants");
      std::memcpy(constants.data(), camera_bytes.data(), sizeof(constants));
      BeginTaken(constants, at == 0);
      om::ClearMotionTargets();
      rig.Write(vertices, SPOKES, indices);
      // The depth alone first, with the game's own shader: a pixel ours then loses has another depth.
      rig.Bind(host, SPOKES);
      context->PSSetShader(nullptr, nullptr, 0);
      rig.Draw(SPOKES, nullptr);
      const auto depth_alone = ReadTexture(depth_texture.Get(), 4);
      rig.Bind(host, SPOKES);
      rig.Draw(SPOKES, host.rows.data());
      written = ReadTarget();
      for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
        uint32_t stored = 0;
        std::memcpy(&stored, &depth_alone[pixel * 4], 4);
        if ((stored & 0xFFFFFF) != 0xFFFFFF && written.Depth(pixel) == 0.f) lost[at].push_back(pixel);
      }
      EndFrame();
    }
    return written;
  };
  const Written before = run(BEFORE, {});
  const auto lost_before = lost;
  const std::string name = std::string("T-SEA ") + of->name;
  const Written written = run(ROW, {});
  Check(lost[0].empty() && lost[1].empty(), name + ": no pixel lost behind the game's depth alone",
        std::format("{} and {} lost (the form before: {} and {})", lost[0].size(), lost[1].size(), lost_before[0].size(), lost_before[1].size()));
  const auto finished = blob(of->frames[1], of->motion);
  const auto depths = blob(of->frames[1], of->depth);
  std::vector<std::array<float, 2>> motion(size_t{WIDTH} * HEIGHT);
  size_t replaced = 0;
  size_t not_known = 0;
  size_t others = 0;
  for (size_t at = 0; at < motion.size(); ++at) {
    std::memcpy(&motion[at], &finished[at * 16], 8);
    float depth = 0.f;
    std::memcpy(&depth, &depths[at * 4], 4);
    const float ours = written.Depth(at);
    // The recording drew the form before: its depth to the bit. A hull at the water's line is as near as motion.hlsli MotionDepthMatches allows.
    if (ours == 0.f || std::fabs(before.Depth(at)) != std::fabs(depth)) {
      ++others;
      continue;
    }
    ++replaced;
    not_known += (ours < 0.f ? 1u : 0u);
    motion[at] = written.Motion(at);
  }
  std::ofstream(control_header, std::ios::binary).write(reinterpret_cast<const char*>(motion.data()), static_cast<std::streamsize>(motion.size() * 8));
  Check(std::fabs(static_cast<double>(replaced) - of->judged) <= 0.005 * of->judged && not_known == 0, name + ": the sea's visible pixels",
        std::format("{} (the judge: {:.0f}), {} not known, {} others kept", replaced, of->judged, not_known, others));
  const Written numbered = run(ROW, ByNumber());
  Check(numbered.motion == written.motion && numbered.depth == written.depth, name + ": by the vertex number the same bits under a camera that stands");
}

}  // namespace sea
