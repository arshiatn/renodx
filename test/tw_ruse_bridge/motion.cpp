// R.U.S.E.'s motion of units (src/games/ruse/bridge_replay.hpp DrawObjectMotion, bridge.hpp NoteCameraPass and
// ClipToPreviousClip) on the GPU, no helper: argv[1] the census cso folder.
// 14a. Every motion program (replay_shaders.h `motion`) streamed out beside its replay shader on random vertices and
//    constants: its position now is the replay shader's on b0, its position then the replay shader's on b2, the rasterizer's
//    the replay shader's on b0 with b3's two rows as the camera's first, relative 1e-4.
// 14b. Four frames at the trace's world places (near 1.1e6 / 2.2e6) through the game's own vertex shaders on D3D9, camera
//    moving, jitter on, at 3840 x 2160 and at 1920 x 1080: the motion texture against each pixel's answer in doubles.
//    Moving: two boxes of one mesh 600 units apart whose draw order swaps, a box drawn twice (and a new one of its mesh 700
//    beside it, drawn last), three soldiers of one mesh in a row of which the first is gone, a soldier 80 m from the camera, a
//    soldier that stands and moves its bones (200 m), a blended box that writes the depth, a box behind a wall. Standing: the
//    ground, the wall, a box whose sun view changes, a soldier with another draw's bones above its own. A box that jumps
//    1,400 units. Third frame: all stand, a third box of the first mesh comes in 600 beside, drawn first. Fourth: the
//    camera stands too.
//    Bars (N\oldg\final\brief_ruse_motion.md, before the data): a. moving 0.05 px and one step of a half on 99.5 % of the
//    pixels, the near soldier 0.1; b. standing ones, the jumped and the new box: the camera's motion in bits, and counted;
//    c. the hidden box shows nowhere; d. behind the last frame's camera 0; the camera's own motion within 0.02 px and a
//    step, 0 in bits everywhere with a camera that stands (the game's last-frame matrix 10 float steps off, as recorded).
//    The 0.05 comes from float sums at 200 m (0.023 to 0.039 there, near.py); at 120 m right code reaches 0.042 fused,
//    0.065 not fused: green there on a card that fuses.
// 14c. The cost once, no bar: the trace's 1,806 draws, 152 moving; the same with 300 soldiers of one mesh; 83 buffer writes.
// 14d. The frame's first draw with another camera (half the near plane): the camera's motion as the game's c4-c7 give it, and
//    the game's c0-c3 in the frame after it; one such draw between the others: counted, nothing else changes. Everything
//    unbound after the step. Objects that can't be made: the camera's motion, the row stays On, no second try; the
//    proxy's device made again: the units' motion is back. The row Off: nothing recorded, the camera's motion in bits.
// Faults (run.ps1 -Motion -Fault): swapped, shift, raster, bones, ghost, inverse, game_rows, walk, blended, reach, other_camera,
// lost.
#include "test/tw_ruse_bridge/scene.hpp"

#include <chrono>
#include <random>

namespace replay = ruse::replay;

namespace {

constexpr uint32_t RIGID = 0x022A2A5A;    // camera c0, object matrix c4
constexpr uint32_t SUNLIT = 0x0B75F4CA;   // camera c0, sun view c4, object matrix c8
constexpr uint32_t SKINNED = 0x4384E30A;  // bones c0, camera c192, object matrix c200
constexpr uint64_t GROUND_DECLARATION = 0xDEC0;
constexpr uint64_t RIGID_DECLARATION = 0xDEC1;
constexpr uint64_t SKINNED_DECLARATION = 0xDEC2;
constexpr uint64_t GROUND_VERTICES = 0xB000;
constexpr uint64_t INDICES = 0xB001;
constexpr uint64_t MESHES = 0xB100;  // + the mesh

struct SoldierVertex {
  std::array<float, 3> position;
  std::array<uint8_t, 4> bones;
  std::array<float, 4> weights;
};

struct Thing {
  uint32_t id = 0;  // its colour in the id picture
  uint32_t mesh = 0;
  uint32_t shader = RIGID;
  std::array<float, 12> matrix = {};
  std::array<float, 12> bone = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  bool blended = false;
  const std::array<float, 16>* camera = nullptr;  // a camera of its own (null: the scene's)
};

const replay::ReplayShader* ShaderOf(uint32_t hash) {
  const auto found = std::ranges::lower_bound(replay::SHADERS, hash, {}, &replay::ReplayShader::hash);
  REQUIRE(found != replay::SHADERS.end() && found->hash == hash);
  return &*found;
}

Matrix Affine(const std::array<float, 12>& rows) {
  Matrix result = {};
  std::ranges::copy(rows, result.begin());
  result[15] = 1.0;
  return result;
}

// A step of the half `value` is stored as.
double HalfStep(double value) {
  return std::exp2(std::floor(std::log2(std::max(std::abs(value), 6.2e-5))) - 10.0);
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  REQUIRE(argc > 1);
  const std::string census = argv[1];
  Devices devices = MakeDevices();
  auto* host = devices.host.Get();
  auto* context = devices.context.Get();
  mock::Device proxy_device;
  proxy_device.native = devices.proxy;
  renodx::utils::device_proxy::proxy_device_reshade = &proxy_device;
  struct HostDevice : mock::Device {
    IDirect3DDevice9Ex* host = nullptr;
    uint64_t get_native() const override { return reinterpret_cast<uint64_t>(host); }
    reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d9; }
  } host_device;
  host_device.host = host;
  mock::CommandList command_list;
  command_list.owner = &host_device;
  auto& state = bridge::state;
  auto& kept = replay::state;
  // The replay at the present, with the frame's camera as addon.cpp hands it.
  const auto replay_frame = [&state] {
    std::array<double, 16> view_projection = {};
    std::array<double, 16> inverse = {};
    REQUIRE(bridge::FindCamera(state.camera, &view_projection, &inverse));
    replay::Replay(inverse);
  };

  // 14a.
  {
    constexpr UINT POINTS = 64;
    std::mt19937 random(1);
    std::uniform_real_distribution<float> spread(-1.f, 1.f);
    std::array<std::vector<float>, 2> constants;
    for (auto& values : constants) {
      values.resize(1024);
      std::ranges::generate(values, [&] { return spread(random); });
    }
    std::vector<float> conversion(32 * 4, 0.f);
    std::fill_n(conversion.begin(), 16 * 4, 1.f);
    const auto make_buffer = [&](std::span<const float> data, UINT bind) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(data.size_bytes()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = bind};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
      ComPtr<ID3D11Buffer> buffer;
      REQUIRE(SUCCEEDED(devices.proxy->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
      return buffer;
    };
    const std::array<ComPtr<ID3D11Buffer>, 2> frames = {make_buffer(constants[0], D3D11_BIND_CONSTANT_BUFFER),
                                                        make_buffer(constants[1], D3D11_BIND_CONSTANT_BUFFER)};
    const ComPtr<ID3D11Buffer> unscaled = make_buffer(conversion, D3D11_BIND_CONSTANT_BUFFER);
    ComPtr<ID3D11Buffer> streamed;
    ComPtr<ID3D11Buffer> staging;
    const D3D11_BUFFER_DESC streamed_desc = {.ByteWidth = POINTS * 48, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = POINTS * 48, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    REQUIRE(SUCCEEDED(devices.proxy->CreateBuffer(&streamed_desc, nullptr, streamed.GetAddressOf())));
    REQUIRE(SUCCEEDED(devices.proxy->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf())));
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 3> ENTRIES = {{{0, "SV_Position", 0, 0, 4, 0}, {0, "TEXCOORD", 0, 0, 4, 0}, {0, "TEXCOORD", 1, 0, 4, 0}}};
    // The positions a program gives, `entries` of 4 floats a vertex.
    const auto stream = [&](std::span<const uint8_t> code, ID3D11InputLayout* layout, ID3D11Buffer* vertices, UINT stride, UINT entries,
                            ID3D11Buffer* now, ID3D11Buffer* before, ID3D11Buffer* raster) {
      ComPtr<ID3D11VertexShader> vertex_shader;
      ComPtr<ID3D11GeometryShader> stream_out;
      const UINT out_stride = entries * 16;
      REQUIRE(SUCCEEDED(devices.proxy->CreateVertexShader(code.data(), code.size(), nullptr, vertex_shader.GetAddressOf())));
      REQUIRE(SUCCEEDED(devices.proxy->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), ENTRIES.data(), entries, &out_stride, 1,
                                                                            D3D11_SO_NO_RASTERIZED_STREAM, nullptr, stream_out.GetAddressOf())));
      const std::array<ID3D11Buffer*, 4> buffers = {now, unscaled.Get(), before, raster};
      const UINT zero = 0;
      context->VSSetConstantBuffers(0, 4, buffers.data());
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->GSSetShader(stream_out.Get(), nullptr, 0);
      context->IASetInputLayout(layout);
      context->IASetVertexBuffers(0, 1, &vertices, &stride, &zero);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
      context->SOSetTargets(1, streamed.GetAddressOf(), &zero);
      context->Draw(POINTS, 0);
      ID3D11Buffer* const none = nullptr;
      context->SOSetTargets(1, &none, &zero);
      context->GSSetShader(nullptr, nullptr, 0);
      context->CopyResource(staging.Get(), streamed.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
      std::vector<float> values(size_t{POINTS} * entries * 4);
      std::memcpy(values.data(), mapped.pData, values.size() * sizeof(float));
      context->Unmap(staging.Get(), 0);
      return values;
    };
    uint32_t programs = 0;
    uint32_t equal_bits = 0;
    uint32_t wrong = 0;
    double worst = 0;
    for (const auto& shader : replay::SHADERS) {
      CHECK(shader.motion.empty() == (shader.clip < 0 || shader.model == -2));
      if (shader.motion.empty()) continue;
      ++programs;
      std::vector<float> vertices;
      for (UINT point = 0; point < POINTS; ++point) {
        for (const auto& input : std::span(shader.inputs).first(shader.input_count)) {
          for (int channel = 0; channel < 4; ++channel) {
            vertices.push_back(std::strcmp(input.semantic, "BLENDINDICES") == 0 ? static_cast<float>(random() % 60) : spread(random));
          }
        }
      }
      std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
      for (const auto& input : std::span(shader.inputs).first(shader.input_count)) {
        elements.push_back({input.semantic, input.semantic_index, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(elements.size() * 16),
                            D3D11_INPUT_PER_VERTEX_DATA, 0});
      }
      ComPtr<ID3D11InputLayout> layout;
      REQUIRE(SUCCEEDED(devices.proxy->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), shader.code.data(), shader.code.size(),
                                                         layout.GetAddressOf())));
      const ComPtr<ID3D11Buffer> buffer = make_buffer(vertices, D3D11_BIND_VERTEX_BUFFER);
      const UINT stride = shader.input_count * 16u;
      // b3: two rows neither b0 nor b2 holds.
      std::array<float, 8> raster_rows = {};
      std::ranges::generate(raster_rows, [&] { return spread(random); });
      std::vector<float> raster_constants = constants[0];
      std::ranges::copy(raster_rows, raster_constants.begin() + (static_cast<size_t>(shader.clip) * 4));
      const std::array<ComPtr<ID3D11Buffer>, 3> inputs = {make_buffer(raster_constants, D3D11_BIND_CONSTANT_BUFFER), frames[0], frames[1]};
      std::array<std::vector<float>, 3> wanted;
      std::ranges::transform(inputs, wanted.begin(), [&](const auto& input) {
        return stream(shader.code, layout.Get(), buffer.Get(), stride, 1, input.Get(), nullptr, nullptr);
      });
      const std::vector<float> got = stream(shader.motion, layout.Get(), buffer.Get(), stride, 3, frames[0].Get(), frames[1].Get(),
                                            make_buffer(raster_rows, D3D11_BIND_CONSTANT_BUFFER).Get());
      double error = 0;
      bool bits = true;
      for (size_t index = 0; index < size_t{POINTS} * 4; ++index) {
        for (size_t entry = 0; entry < wanted.size(); ++entry) {
          const float value = got[((index / 4) * 12) + (entry * 4) + (index % 4)];
          const float answer = wanted[entry][index];
          bits = bits && std::bit_cast<uint32_t>(value) == std::bit_cast<uint32_t>(answer);
          if (std::isfinite(value) != std::isfinite(answer)) {
            error = 1.0;
          } else if (std::isfinite(answer)) {
            error = std::max(error, std::abs(static_cast<double>(value) - answer) / std::max(1.0, static_cast<double>(std::abs(answer))));
          }
        }
      }
      equal_bits += bits ? 1u : 0u;
      wrong += (error > 1e-4) ? 1u : 0u;
      worst = std::max(worst, error);
    }
    std::printf("14a: %u motion programs, %u equal to the replay shader in bits, worst %.2e, %u over 1e-4\n", programs, equal_bits, worst, wrong);
    CHECK(programs == 233);
    CHECK(wrong == 0);
  }

  // The game's shaders and meshes.
  std::unordered_map<uint32_t, ComPtr<IDirect3DVertexShader9>> vertex_shaders;
  for (const auto& [hash, name] : {std::pair{RIGID, "0x022A2A5A"}, std::pair{SUNLIT, "0x0B75F4CA"}, std::pair{SKINNED, "0x4384E30A"},
                                   std::pair{replay::GROUND_SHADER, "0xF01502EA"}}) {
    const std::vector<uint8_t> code = ReadFile(census + "\\" + name + ".vs_3_0.cso");
    REQUIRE(!code.empty());
    REQUIRE(SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()), vertex_shaders[hash].GetAddressOf())));
  }
  GroundDraw ground_draw = {.shader = vertex_shaders[replay::GROUND_SHADER]};
  constexpr std::array<D3DVERTEXELEMENT9, 2> GROUND_LAYOUT = {{{0, 0, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(GROUND_LAYOUT.data(), ground_draw.layout.GetAddressOf())));
  // The shaders' other inputs (normal, texture coordinates) from the position: only outputs nothing reads need them.
  constexpr std::array<D3DVERTEXELEMENT9, 8> SOLDIER_LAYOUT = {{
      {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
      {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
      {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TANGENT, 0},
      {0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
      {0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
      {0, 12, D3DDECLTYPE_UBYTE4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDINDICES, 0},
      {0, 16, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDWEIGHT, 0},
      D3DDECL_END(),
  }};
  ComPtr<IDirect3DVertexDeclaration9> soldier_layout;
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(SOLDIER_LAYOUT.data(), soldier_layout.GetAddressOf())));
  ComPtr<IDirect3DPixelShader9> flat_ps;
  const ComPtr<ID3DBlob> flat_code = Compile(FLAT_PS, "ps_3_0");
  REQUIRE(SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(flat_code->GetBufferPointer()), flat_ps.GetAddressOf())));

  // Every mesh the same box, 200 units wide, its middle off its origin.
  std::array<SoldierVertex, 8> box = {};
  for (size_t corner = 0; corner < box.size(); ++corner) {
    box[corner] = {.position = {((corner & 1) != 0 ? 120.f : -80.f), ((corner & 2) != 0 ? 100.f : -100.f), ((corner & 4) != 0 ? 130.f : -70.f)},
                   .weights = {1.f, 0.f, 0.f, 0.f}};
  }
  constexpr std::array<uint16_t, 36> BOX_INDICES = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
  const auto mirror = [&](uint64_t handle, std::span<const uint8_t> bytes) {
    host_device.back_buffer.buffer.size = bytes.size();
    std::vector<uint8_t> written(bytes.begin(), bytes.end());
    void* pointer = written.data();
    replay::OnMapBuffer(&host_device, {handle}, 0, UINT64_MAX, reshade::api::map_access::write_only, &pointer);
    replay::OnUnmapBuffer(&host_device, {handle});
  };
  const auto bytes_of = [](const auto& values) {
    return std::span(reinterpret_cast<const uint8_t*>(values.data()), values.size() * sizeof(values[0]));
  };
  // The ground's quad as a list: six of the box's first indices don't name it, its own follow them.
  constexpr std::array<uint16_t, 6> GROUND_INDICES = {0, 1, 2, 2, 1, 3};
  std::vector<uint16_t> indices(BOX_INDICES.begin(), BOX_INDICES.end());
  indices.insert(indices.end(), GROUND_INDICES.begin(), GROUND_INDICES.end());
  const auto fill_mirrors = [&](uint32_t meshes) {
    mirror(INDICES, bytes_of(indices));
    mirror(GROUND_VERTICES, bytes_of(GROUND_QUAD));
    for (uint32_t mesh = 0; mesh < meshes; ++mesh) mirror(MESHES + mesh, bytes_of(box));
  };
  const auto declare = [&](uint64_t handle, std::vector<reshade::api::input_element> elements) {
    const reshade::api::pipeline_subobject input = {.type = reshade::api::pipeline_subobject_type::input_layout,
                                                    .count = static_cast<uint32_t>(elements.size()), .data = elements.data()};
    replay::OnInitPipeline(&host_device, {}, 1, &input, {handle});
  };
  using reshade::api::format;
  declare(GROUND_DECLARATION, {{.semantic = "POSITION", .format = format::r16g16b16a16_sint}});
  declare(RIGID_DECLARATION, {{.semantic = "POSITION", .format = format::r32g32b32_float}});
  declare(SKINNED_DECLARATION, {{.semantic = "POSITION", .format = format::r32g32b32_float},
                                {.semantic = "BLENDINDICES", .format = format::r8g8b8a8_uint, .offset = 12},
                                {.semantic = "BLENDWEIGHT", .format = format::r32g32b32a32_float, .offset = 16}});

  // What the add-on sees of a draw: the game's constants, its streams and states, OnDraw, Record.
  std::mt19937 random(7);
  std::uniform_real_distribution<float> any(-50.f, 50.f);
  const auto push = [&](uint32_t first, std::span<const float> values) {
    bridge::OnPushConstants(2, first * 4, static_cast<uint32_t>(values.size()), values.data());
    host->SetVertexShaderConstantF(first, values.data(), static_cast<UINT>(values.size() / 4));
  };
  const auto announce = [&](const Thing& thing, const std::array<float, 16>& scene_rows) {
    const std::array<float, 16>& rows = (thing.camera != nullptr ? *thing.camera : scene_rows);
    std::array<float, 16> sun = {};
    std::ranges::generate(sun, [&] { return any(random); });
    if (thing.shader == SKINNED) {
      push(192, rows);
      push(196, sun);
      push(200, thing.matrix);
      // Another draw's bones above its own.
      std::array<float, 48 * 4> garbage = {};
      std::ranges::generate(garbage, [&] { return any(random); });
      push(0, garbage);
      push(0, thing.bone);
    } else if (thing.shader == SUNLIT) {
      push(0, rows);
      push(4, sun);
      push(8, thing.matrix);
    } else {
      push(0, rows);
      push(4, thing.matrix);
    }
    kept.declaration = (thing.shader == SKINNED) ? SKINNED_DECLARATION : RIGID_DECLARATION;
    kept.streams = {MESHES + thing.mesh, 0xBAD0 + (random() % 16)};  // slot 1: what an earlier draw left there
    kept.offsets = {};
    kept.strides = {sizeof(SoldierVertex)};
    kept.index_buffer = INDICES;
    kept.index_offset = 0;
    kept.index_size = 2;
    kept.blended = thing.blended;
    const replay::ReplayShader* shader = ShaderOf(thing.shader);
    bridge::OnDraw(&command_list, shader->clip);
    replay::Record(shader, 0u, static_cast<uint32_t>(BOX_INDICES.size()), 0, 0);
  };

  const Matrix last_camera = ToDouble(VIEW_PROJECTION);
  const Matrix inverse_camera = Inverse(last_camera);
  const Ground ground = MakeGround(inverse_camera);
  // The camera's eye and axes, for places given in view units (x right, y up, distance).
  const std::array<double, 3> eye = {inverse_camera[2] / inverse_camera[14], inverse_camera[6] / inverse_camera[14], inverse_camera[10] / inverse_camera[14]};
  const auto axis = [&](size_t row) {
    const double length = std::hypot(last_camera[row * 4], last_camera[(row * 4) + 1], last_camera[(row * 4) + 2]);
    return std::array<double, 3>{last_camera[row * 4] / length, last_camera[(row * 4) + 1] / length, last_camera[(row * 4) + 2] / length};
  };
  const std::array<double, 3> right = axis(0);
  const std::array<double, 3> up = axis(1);
  const std::array<double, 3> forward = axis(3);
  const auto matrix_at = [&](double x, double y, double distance, double angle, double scale = 1.0) {
    std::array<float, 12> rows = {static_cast<float>(std::cos(angle) * scale), static_cast<float>(-std::sin(angle) * scale), 0, 0,
                                  static_cast<float>(std::sin(angle) * scale), static_cast<float>(std::cos(angle) * scale), 0, 0,
                                  0, 0, static_cast<float>(scale), 0};
    for (size_t row = 0; row < 3; ++row) {
      rows[(row * 4) + 3] = static_cast<float>(eye[row] + (x * right[row]) + (y * up[row]) + (distance * forward[row]));
    }
    return rows;
  };
  const auto bone_at = [](double angle, float x, float z) {
    return std::array<float, 12>{static_cast<float>(std::cos(angle)), 0, static_cast<float>(std::sin(angle)), x, 0, 1, 0, 10.f,
                                 static_cast<float>(-std::sin(angle)), 0, static_cast<float>(std::cos(angle)), z};
  };
  enum Id : uint32_t { GROUND_ID = 1, PAIR_1, PAIR_2, DOUBLED, NEW_BOX, ROW_1, ROW_2, ROW_3, NEAR_SOLDIER, STANDING_LIMBS, SUN_BOX, STANDING_SOLDIER, WALL, HIDDEN, JUMPED, BLENDED, LATE_BOX, LABEL, IDS };
  constexpr std::array<const char*, IDS> NAMES = {"sky", "ground", "pair 1", "pair 2", "drawn twice", "new box", "row 1", "row 2", "row 3", "near soldier",
                                                  "limbs", "sun box", "standing soldier", "wall", "hidden", "jumped", "blended", "late box", "label"};
  constexpr uint32_t MESH_COUNT = 12;
  // The frame's things but the ground, in draw order; from the second frame on they stay where they are.
  const auto things_of = [&](int frame) {
    const double t = (frame == 0 ? 0.0 : 1.0);
    const double dx = 80.0 * t;
    const double dy = 60.0 * t;
    std::vector<Thing> things;
    if (frame >= 2) {
      things.push_back({.id = LATE_BOX, .mesh = 0, .matrix = matrix_at(-5800 + 80, 1060, 12000, 0.3)});
    }
    const Thing pair_1 = {.id = PAIR_1, .mesh = 0, .matrix = matrix_at(-7000 + dx, 1000 + dy, 12000, 0.3)};
    const Thing pair_2 = {.id = PAIR_2, .mesh = 0, .matrix = matrix_at(-6400 + dx, 1000 + dy, 12000, 0.3)};
    things.push_back(frame == 0 ? pair_1 : pair_2);
    things.push_back(frame == 0 ? pair_2 : pair_1);
    const Thing doubled = {.id = DOUBLED, .mesh = 1, .matrix = matrix_at(-4500 + dx, 1000 + dy, 12000, 0.7)};
    things.push_back(doubled);
    things.push_back(doubled);
    const auto walk = bone_at(0.2 + (0.1 * t), 30.f + static_cast<float>(10.0 * t), 20.f);
    if (frame == 0) {
      things.push_back({.id = ROW_1, .mesh = 2, .shader = SKINNED, .matrix = matrix_at(-2000, 1000, 12000, 1.1), .bone = walk});
    }
    things.push_back({.id = ROW_2, .mesh = 2, .shader = SKINNED, .matrix = matrix_at(-1400 + dx, 1000 + dy, 12000, 1.1), .bone = walk});
    things.push_back({.id = ROW_3, .mesh = 2, .shader = SKINNED, .matrix = matrix_at(-800 + dx, 1000 + dy, 12000, 1.1), .bone = walk});
    things.push_back({.id = NEAR_SOLDIER, .mesh = 3, .shader = SKINNED, .matrix = matrix_at(1000 + dx, 1900 + dy, 8000, 0.4 + (0.05 * t)), .bone = walk});
    things.push_back({.id = STANDING_LIMBS, .mesh = 4, .shader = SKINNED, .matrix = matrix_at(5000, 1667, 20000, 2.0), .bone = bone_at(0.5 * t, 0.f, 0.f)});
    things.push_back({.id = SUN_BOX, .mesh = 5, .shader = SUNLIT, .matrix = matrix_at(-7000, 3500, 12000, 0.1)});
    things.push_back({.id = STANDING_SOLDIER, .mesh = 6, .shader = SKINNED, .matrix = matrix_at(-5000, 3500, 12000, 0.9), .bone = bone_at(0.3, 5.f, 5.f)});
    things.push_back({.id = WALL, .mesh = 7, .matrix = matrix_at(4500, 1000, 9000, 0.0, 8.0)});
    things.push_back({.id = HIDDEN, .mesh = 8, .matrix = matrix_at(6000 + dx, 1000 + dy, 12000, 0.2)});
    things.push_back({.id = JUMPED, .mesh = 9, .matrix = matrix_at(frame == 0 ? -3000 : -1600, 3500, 12000, 0.2)});
    things.push_back({.id = BLENDED, .mesh = 10, .matrix = matrix_at(4500 + dx, 3700 + dy, 12000, 0.2), .blended = true});
    if (frame > 0) {
      things.push_back({.id = NEW_BOX, .mesh = 1, .matrix = matrix_at(-4500 + dx + 560, 1000 + dy + 420, 12000, 0.7)});
    }
    return things;
  };

  // The number before `words` in the trace line.
  const auto count_of = [](std::string_view words) {
    for (const auto& line : logged) {
      if (const size_t end = line.find(words); end != std::string::npos) {
        return static_cast<uint32_t>(std::stoul(line.substr(line.rfind(' ', end - 1) + 1)));
      }
    }
    return UINT32_MAX;
  };
  // Each frame's camera 60 and 20 units on.
  const auto camera_at = [&](double back) {
    return ToFloat(Multiply(last_camera, {1, 0, 0, 60 * back, 0, 1, 0, 20 * back, 0, 0, 1, 0, 0, 0, 0, 1}));
  };

  // 14b.
  for (const auto [width, height] : {std::array<UINT, 2>{WIDTH, HEIGHT}, std::array<UINT, 2>{WIDTH / 2, HEIGHT / 2}}) {
    std::printf("14b at %u x %u\n", width, height);
    state = bridge::State{};
    state.width = width;
    state.height = height;
    state.display_width = DISPLAY_WIDTH;
    state.display_height = DISPLAY_HEIGHT;
    state.viewport_is_frame_sized = true;
    state.enabled = true;
    REQUIRE(bridge::MakeObjects(host, __bridge_quad, __bridge_prepare, __bridge_writeback));
    state.ready = true;
    state.reset = false;
    kept.enabled = true;
    kept.motion = true;
    kept.recording = true;
    kept.previous.clear();
    kept.previous_whole = false;
    fill_mirrors(MESH_COUNT);
    const ComPtr<IDirect3DTexture9> depth_texture = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, width, height);
    const ComPtr<IDirect3DTexture9> id_texture = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, width, height);
    REQUIRE(depth_texture != nullptr && id_texture != nullptr);
    const ComPtr<IDirect3DSurface9> depth_surface = Level(depth_texture.Get());
    const ComPtr<IDirect3DSurface9> id_surface = Level(id_texture.Get());
    state.depth_stencil = reinterpret_cast<uint64_t>(depth_surface.Get());
    state.intz_depths.insert(state.depth_stencil);
    constexpr int FRAMES = 4;
    // The last two the same.
    std::array<std::array<float, 16>, FRAMES> cameras = {};
    for (int frame = 0; frame < FRAMES; ++frame) {
      cameras[frame] = camera_at(std::max(2 - frame, 0));
    }
    const std::array<IDirect3DSurface9*, 3> inputs = {state.color.host_surface.Get(), state.depth.host_surface.Get(), state.motion.host_surface.Get()};
    const std::array<IDirect3DBaseTexture9*, 2> sources = {id_texture.Get(), depth_texture.Get()};
    // Evaluate's prepare pass alone: the camera's motion.
    const auto prepare = [&](const std::array<float, 36>& camera) {
      const std::array<float, 44> constants = bridge::PrepareConstants(camera, width, height, 1.f, {.Width = width, .Height = height});
      host->BeginScene();
      bridge::DrawQuad(host, inputs, state.prepare.Get(), sources, constants);
      host->EndScene();
      bridge::HandToProxy(host, context);
      return ReadProxy(devices, state.motion.proxy.Get(), 4);
    };
    struct Shown {
      std::vector<uint8_t> ids;
      std::vector<uint8_t> depth;
      std::vector<uint8_t> camera_motion;
      std::vector<uint8_t> motion;
    };
    // One frame until the bloom's end: `first` (null: none), the ground pre-pass, the camera pass, the things, the prepare pass
    // and the units' motion (`without_target`: its target gone, its objects can't be made). Replay and the next frame's number
    // are the caller's.
    const auto show = [&](const std::array<float, 16>& rows, const std::array<float, 16>& last_rows, const std::vector<Thing>& things,
                          const Thing* first = nullptr, bool without_target = false) {
      const auto draw_thing = [&](const Thing& thing) {
        host->SetVertexShader(vertex_shaders[thing.shader].Get());
        host->SetPixelShader(flat_ps.Get());
        host->SetVertexDeclaration(soldier_layout.Get());
        host->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        host->SetRenderState(D3DRS_ALPHABLENDENABLE, thing.blended ? TRUE : FALSE);
        const std::array<float, 4> colour = {static_cast<float>(thing.id) / 255.f, 0, 0, 1};
        host->SetPixelShaderConstantF(0, colour.data(), 1);
        announce(thing, rows);
        host->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, static_cast<UINT>(box.size()), static_cast<UINT>(BOX_INDICES.size() / 3), BOX_INDICES.data(),
                                     D3DFMT_INDEX16, box.data(), sizeof(SoldierVertex));
      };
      host->SetRenderTarget(0, id_surface.Get());
      host->SetDepthStencilSurface(depth_surface.Get());
      host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0);
      for (const auto [render_state, value] : std::initializer_list<std::pair<D3DRENDERSTATETYPE, DWORD>>{
               {D3DRS_ZENABLE, TRUE}, {D3DRS_ZWRITEENABLE, TRUE}, {D3DRS_ZFUNC, D3DCMP_LESSEQUAL}, {D3DRS_SRCBLEND, D3DBLEND_ONE}, {D3DRS_DESTBLEND, D3DBLEND_ZERO}}) {
        host->SetRenderState(render_state, value);
      }
      if (first != nullptr) {
        host->BeginScene();
        draw_thing(*first);
        host->EndScene();
      }
      // The ground pre-pass, then the camera pass: last frame's matrix as the game gives it, one number 10 float steps off.
      std::array<float, 13 * 4> ground_constants = {};
      std::ranges::copy(rows, ground_constants.begin());
      std::ranges::copy(ground.box_min, ground_constants.begin() + 44);
      std::ranges::copy(ground.box_max, ground_constants.begin() + 48);
      push(0, ground_constants);
      kept.declaration = GROUND_DECLARATION;
      kept.streams = {GROUND_VERTICES};
      kept.offsets = {};
      kept.strides = {8};
      kept.index_buffer = INDICES;
      kept.index_offset = 0;
      kept.index_size = 2;
      kept.blended = false;
      bridge::OnDraw(&command_list, 0);
      replay::Record(ShaderOf(replay::GROUND_SHADER), 0u, 6, static_cast<uint32_t>(BOX_INDICES.size()), 0);
      const std::array<float, 4> ground_colour = {static_cast<float>(GROUND_ID) / 255.f, 0, 0, 1};
      host->SetPixelShaderConstantF(0, ground_colour.data(), 1);
      DrawGround(host, ground_draw, flat_ps.Get(), ground, nullptr, rows);
      std::ranges::copy(last_rows, state.pixel_registers.begin());
      state.pixel_registers[3] = std::bit_cast<float>(std::bit_cast<uint32_t>(state.pixel_registers[3]) + 10u);
      std::ranges::copy(ToFloat(Inverse(ToDouble(rows))), state.pixel_registers.begin() + 16);
      bridge::NoteCameraPass();
      host->BeginScene();
      std::ranges::for_each(things, draw_thing);
      host->EndScene();
      host->SetDepthStencilSurface(nullptr);

      Shown shown = {.camera_motion = prepare(state.camera)};
      shown.depth = ReadProxy(devices, state.depth.proxy.Get(), 4);
      shown.ids = ReadHost(host, id_surface.Get(), 4);
      kept.log_motion = true;
      logged.clear();
      const ComPtr<ID3D11Texture2D> target = state.motion.proxy;
      if (without_target) {
        state.motion.proxy.Reset();
      }
      replay::DrawObjectMotion(context);
      state.motion.proxy = target;
      shown.motion = ReadProxy(devices, state.motion.proxy.Get(), 4);
      return shown;
    };
    // Standing, moved at their matrix, by the nearest place, without a past.
    constexpr std::array<std::array<uint32_t, 4>, FRAMES> COUNTS = {{{0, 0, 0, 0}, {4, 1, 8, 2}, {15, 0, 0, 1}, {16, 0, 0, 0}}};
    for (int frame = 0; frame < FRAMES; ++frame) {
      state.jitter = {0.31f - (0.2f * static_cast<float>(frame)), -0.17f + (0.13f * static_cast<float>(frame))};
      const std::array<float, 16>& rows = cameras[frame];
      const std::vector<Thing> things = things_of(frame);
      const auto [ids, depth, camera_motion, motion] = show(rows, cameras[std::max(frame - 1, 0)], things);
      if (frame == 1) {
        // d. Every point behind the last frame's camera.
        std::array<float, 36> behind = state.camera;
        for (size_t index = 12; index < 16; ++index) behind[index] = -behind[index];
        const std::vector<uint8_t> none = prepare(behind);
        CHECK(std::ranges::all_of(none, [](uint8_t value) { return value == 0; }));
      }

      if (frame > 0) {
        const std::array<uint32_t, 4> counts = {count_of(" standing"), count_of(" moved at their matrix"), count_of(" by the nearest place"),
                                                count_of(" without a past")};
        std::printf("frame %d: %u standing, %u at their matrix, %u by the nearest place, %u without a past\n", frame, counts[0], counts[1], counts[2], counts[3]);
        CHECK(counts == COUNTS[frame]);

        const Matrix drawn = ToDouble(rows);
        const Matrix inverse = Inverse(drawn);
        const Matrix previous = ToDouble(cameras[frame - 1]);
        const std::vector<Thing> before = things_of(frame - 1);
        struct Moved {
          bool known = false;
          Matrix to_previous_clip = {};
        };
        std::array<Moved, IDS> moved = {};
        for (const auto& thing : things) {
          const auto past = std::ranges::find(before, thing.id, &Thing::id);
          if (thing.id == JUMPED || past == before.end() || (past->matrix == thing.matrix && past->bone == thing.bone)) continue;
          const Matrix now = Multiply(Affine(thing.matrix), thing.shader == SKINNED ? Affine(thing.bone) : Affine({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}));
          const Matrix then = Multiply(Affine(past->matrix), thing.shader == SKINNED ? Affine(past->bone) : Affine({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}));
          moved[thing.id] = {.known = true, .to_previous_clip = Multiply(previous, Multiply(then, Inverse(now)))};
        }
        std::array<size_t, IDS> pixels = {};
        std::array<size_t, IDS> wrong = {};
        std::array<double, IDS> largest = {};
        double camera_worst = 0;
        size_t not_still = 0;
        for (UINT y = 0; y < height; ++y) {
          for (UINT x = 0; x < width; ++x) {
            const size_t index = (static_cast<size_t>(y) * width) + x;
            const uint32_t id = ids[(index * 4) + 2];
            REQUIRE(id < IDS);
            ++pixels[id];
            const float z = Float(depth, index);
            if (frame == 3 && std::memcmp(motion.data() + (index * 4), std::array<uint8_t, 4>{}.data(), 4) != 0) ++not_still;
            if (id == GROUND_ID && frame < 3) {
              const double ndc_x = (2.0 * (x + 0.5) / width) - 1.0;
              const double ndc_y = 1.0 - (2.0 * (y + 0.5) / height);
              const Vector last = Transform(previous, Unproject(inverse, ndc_x, ndc_y, z));
              const std::array<double, 2> expected = {((last[0] / last[3]) - ndc_x) * 0.5 * width, (ndc_y - (last[1] / last[3])) * 0.5 * height};
              for (size_t channel = 0; channel < 2; ++channel) {
                camera_worst = std::max(camera_worst, std::abs(Half(camera_motion, (index * 2) + channel) - expected[channel]) - HalfStep(expected[channel]));
              }
            }
            if (!moved[id].known) {
              wrong[id] += (std::memcmp(motion.data() + (index * 4), camera_motion.data() + (index * 4), 4) != 0) ? 1u : 0u;
              continue;
            }
            // Where D3D9 put this pixel's centre, without the jitter.
            const double ndc_x = (2.0 * x / width) - 1.0 - (2.0 * state.jitter[0] / width);
            const double ndc_y = 1.0 - (2.0 * y / height) + (2.0 * state.jitter[1] / height);
            const Vector last = Transform(moved[id].to_previous_clip, Unproject(inverse, ndc_x, ndc_y, z));
            const std::array<double, 2> expected = {((last[0] / last[3]) - ndc_x) * 0.5 * width, (ndc_y - (last[1] / last[3])) * 0.5 * height};
            bool good = true;
            for (size_t channel = 0; channel < 2; ++channel) {
              const double error = std::abs(Half(motion, (index * 2) + channel) - expected[channel]);
              largest[id] = std::max(largest[id], error);
              good = good && error <= (id == NEAR_SOLDIER ? 0.1 : 0.05) + HalfStep(expected[channel]);
            }
            wrong[id] += good ? 0u : 1u;
          }
        }
        for (uint32_t id = 0; id < IDS; ++id) {
          const bool here = id <= GROUND_ID || std::ranges::find(things, id, &Thing::id) != things.end();
          if (!here) continue;
          std::printf("  %-16s %8zu pixels, %s: %zu off (%.3f %%), largest %.3f px\n", NAMES[id], pixels[id], moved[id].known ? "its own motion" : "the camera's in bits",
                      wrong[id], 100.0 * static_cast<double>(wrong[id]) / static_cast<double>(std::max<size_t>(pixels[id], 1)), largest[id]);
          CHECK((pixels[id] > 100) == (id != HIDDEN));
          CHECK(static_cast<double>(wrong[id]) <= (moved[id].known ? 0.005 * static_cast<double>(pixels[id]) : 0.0));
        }
        CHECK(pixels[HIDDEN] == 0);
        if (frame < 3) {
          std::printf("  the camera's motion on the ground: worst %.4f px beyond a half's step\n", camera_worst);
          CHECK(camera_worst <= 0.02);
        } else {
          std::printf("  the camera stands: %zu pixels not 0\n", not_still);
          CHECK(not_still == 0);
        }
      }
      replay_frame();
      CHECK(kept.previous_whole && kept.previous.size() == things.size() + 1);
      ++state.frame;
    }

    // 14d. The camera moves on, the units stand but pair 1.
    std::printf("14d at %u x %u\n", width, height);
    std::vector<Thing> things = things_of(FRAMES - 1);
    int moves = 0;
    const auto move_pair = [&] {
      ++moves;
      std::ranges::find(things, PAIR_1, &Thing::id)->matrix = matrix_at(-7000 + 80 - (80.0 * moves), 1060 + (60.0 * moves), 12000, 0.3);
    };
    double back = 0;  // camera_at's of the last frame
    const auto next = [&](const Thing* first = nullptr, bool without_target = false) {
      const std::array<float, 16> last_rows = camera_at(back);
      --back;
      return show(camera_at(back), last_rows, things, first, without_target);
    };
    const auto finish = [&] {
      replay_frame();
      ++state.frame;
    };
    // The pixels with another motion than the camera's: pair 1's share, and everything else's number.
    const auto own_motion = [&](const Shown& shown) {
      size_t pair = 0;
      size_t own = 0;
      size_t others = 0;
      for (size_t index = 0; index < shown.motion.size() / 4; ++index) {
        const bool differs = std::memcmp(shown.motion.data() + (index * 4), shown.camera_motion.data() + (index * 4), 4) != 0;
        if (shown.ids[(index * 4) + 2] == PAIR_1) {
          ++pair;
          own += differs ? 1u : 0u;
        } else {
          others += differs ? 1u : 0u;
        }
      }
      CHECK(pair > 100);
      return std::pair{static_cast<double>(own) / static_cast<double>(std::max<size_t>(pair, 1)), others};
    };
    using Own = std::pair<double, size_t>;

    // Depth = A + B / view z: half of B is half the near plane.
    std::array<float, 16> half_near = camera_at(-1);
    const double depth_scale = std::hypot(half_near[8], half_near[9], half_near[10]) / std::hypot(half_near[12], half_near[13], half_near[14]);
    half_near[11] = static_cast<float>(0.5 * (half_near[11] + (depth_scale * half_near[15])));
    const Thing label = {.id = LABEL, .mesh = 11, .matrix = matrix_at(-2000, 3500, 12000, 0.2), .camera = &half_near};
    CHECK(own_motion(next(&label)) == (Own{0.0, 0}));
    CHECK(count_of(" another camera") == things.size() + 1);
    CHECK(std::ranges::equal(std::span(state.camera).first(16), cameras[FRAMES - 1]));
    const std::array<float, 16> composed = bridge::ClipToPreviousClip(state.camera);
    const uint32_t rows_frame = std::exchange(state.scene_rows_frame, UINT32_MAX);
    CHECK(composed == bridge::ClipToPreviousClip(state.camera));
    state.scene_rows_frame = rows_frame;
    finish();
    // The frame after it: last frame's kept rows are the label's.
    CHECK(own_motion(next()) == (Own{0.0, 0}));
    CHECK(std::ranges::equal(std::span(state.camera).first(16), std::span(state.pixel_registers).first(16)));
    CHECK(count_of(" standing") == 0 && count_of(" without a past") == COUNTS[FRAMES - 1][0]);
    finish();
    // Between the others.
    move_pair();
    things.insert(things.begin() + 8, label);
    const auto [between, between_others] = own_motion(next());
    std::printf("  a draw with another camera between the others: %u counted; pair 1's own motion on %.2f %% of its pixels, %zu others\n",
                count_of(" another camera"), between * 100.0, between_others);
    CHECK(between >= 0.995 && between_others == 0);
    CHECK(count_of(" another camera") == 1 && count_of(" standing") == COUNTS[FRAMES - 1][0] - 1 && count_of(" by the nearest place") == 1);
    things.erase(things.begin() + 8);
    // Everything unbound.
    {
      ComPtr<ID3D11VertexShader> vertex_shader;
      ComPtr<ID3D11PixelShader> pixel_shader;
      ComPtr<ID3D11RenderTargetView> target;
      ComPtr<ID3D11DepthStencilView> depth;
      ComPtr<ID3D11RasterizerState> rasterizer;
      ComPtr<ID3D11ShaderResourceView> texture;
      ComPtr<ID3D11InputLayout> layout;
      ComPtr<ID3D11Buffer> indices;
      ComPtr<ID3D11Buffer> pixel_constants;
      std::array<ID3D11Buffer*, 4> vertex_constants = {};
      std::array<ID3D11Buffer*, replay::STREAMS> streams = {};
      std::array<UINT, replay::STREAMS> strides = {};
      std::array<UINT, replay::STREAMS> offsets = {};
      DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
      UINT index_offset = 0;
      context->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
      context->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
      context->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
      context->RSGetState(rasterizer.GetAddressOf());
      context->PSGetShaderResources(0, 1, texture.GetAddressOf());
      context->PSGetConstantBuffers(12, 1, pixel_constants.GetAddressOf());
      context->VSGetConstantBuffers(0, 4, vertex_constants.data());
      context->IAGetInputLayout(layout.GetAddressOf());
      context->IAGetVertexBuffers(0, replay::STREAMS, streams.data(), strides.data(), offsets.data());
      context->IAGetIndexBuffer(indices.GetAddressOf(), &index_format, &index_offset);
      CHECK(vertex_shader == nullptr && pixel_shader == nullptr && target == nullptr && depth == nullptr && rasterizer == nullptr);
      CHECK(texture == nullptr && layout == nullptr && indices == nullptr && pixel_constants == nullptr);
      CHECK(std::ranges::count(vertex_constants, nullptr) == 4 && std::ranges::count(streams, nullptr) == replay::STREAMS);
    }
    finish();
    // Its objects can't be made, then no second try, then the proxy's device is another one.
    const auto warned = [] { return std::ranges::any_of(logged, [](const std::string& line) { return line.find("weren't made") != std::string::npos; }); };
    move_pair();
    CHECK(own_motion(next(nullptr, true)) == (Own{0.0, 0}));
    CHECK(warned() && kept.motion && kept.motion_objects.failed);
    finish();
    move_pair();
    CHECK(own_motion(next()) == (Own{0.0, 0}));
    CHECK(!warned());
    finish();
    replay::OnDestroyDevice(&proxy_device);
    move_pair();
    const auto [again, again_others] = own_motion(next());
    std::printf("  the proxy's device made again: pair 1's own motion on %.2f %% of its pixels, %zu others\n", again * 100.0, again_others);
    CHECK(again >= 0.995 && again_others == 0);
    finish();
    // The row Off.
    kept.motion = false;
    kept.recording = false;
    move_pair();
    CHECK(own_motion(next()) == (Own{0.0, 0}));
    CHECK(kept.draws.empty() && kept.constants.empty());
    finish();
    kept.motion = true;
    kept.recording = true;
  }

  // 14c. The trace's draw counts, no D3D9 draws: what the row costs the processor (without the rays the recording is new too).
  // Then 300 soldiers of one mesh, 400 units apart, in place of its units.
  constexpr uint32_t STANDING = 1654;
  constexpr uint32_t COST_MESHES = 40;
  fill_mirrors(COST_MESHES);
  const std::vector<uint8_t> written(1 << 20);
  for (const auto [moving, one_mesh] : {std::pair{152u, false}, std::pair{300u, true}}) {
    std::vector<double> record_ms;
    std::vector<double> motion_ms;
    for (int frame = 0; frame < 42; ++frame) {
      // Until here only the ray-free path's own calls; OnDraw's constant writes to D3D9 are the bridge's as before.
      const auto start = std::chrono::steady_clock::now();
      for (uint32_t index = 0; index < STANDING + moving; ++index) {
        const bool moves = index >= STANDING;
        if (moves && one_mesh) {
          const uint32_t soldier = index - STANDING;
          announce({.id = 1, .mesh = COST_MESHES - 1, .shader = SKINNED,
                    .matrix = matrix_at(-4000.0 + (400.0 * (soldier % 20)) + (40.0 * frame), 400.0 * (soldier / 20), 12000, 0.1)},
                   VIEW_PROJECTION);
          continue;
        }
        const double x = -8000.0 + (10.0 * index) + (moves ? 40.0 * frame : 0.0);
        announce({.id = 1, .mesh = index % COST_MESHES, .shader = (moves && index % 2 == 0) ? SKINNED : RIGID,
                  .matrix = matrix_at(x, 1000.0 + (700.0 * (index % 5)), 12000, 0.1)},
                 VIEW_PROJECTION);
      }
      if (frame == 1) {
        // The game's 83 writes a frame; its two rings' sizes stand in no trace: 1 MB each, the trace line has the real ones.
        for (int write = 0; write < 83; ++write) mirror(0xBEEF, written);
      }
      const auto recorded = std::chrono::steady_clock::now();
      logged.clear();
      replay::DrawObjectMotion(context);
      const auto drawn = std::chrono::steady_clock::now();
      if (frame == 1) {
        CHECK(count_of(" buffer writes this frame") == 83 && count_of(" by the nearest place") == moving);
      }
      if (frame >= 2) {
        record_ms.push_back(std::chrono::duration<double, std::milli>(recorded - start).count());
        motion_ms.push_back(std::chrono::duration<double, std::milli>(drawn - recorded).count());
      } else {
        std::printf("14c: frame %d's motion step %.3f ms (the shaders and boxes made in the second)\n", frame,
                    std::chrono::duration<double, std::milli>(drawn - recorded).count());
      }
      kept.log_next = frame == 0;  // the next frame's line
      replay::Replay({});
      ++state.frame;
    }
    std::ranges::sort(record_ms);
    std::ranges::sort(motion_ms);
    std::printf("14c: %u draws, %u moving%s: recording with the test's own constant writes %.3f ms, match and draws %.3f ms (medians)\n", STANDING + moving, moving, (one_mesh ? " of one mesh" : ""),
                record_ms[record_ms.size() / 2], motion_ms[motion_ms.size() / 2]);
  }

  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
