// Part 18 of tests.cpp (included after its helpers): do the rays hold what Troy draws into its campaign map's baked far shadow map? The
// game's own six shadow shaders draw a made-up piece of campaign into one piece of that map as ATN's session 2, trace_02 has it (the sun's
// place in the map, the camera, the time); the same meshes go through the add-on's captures, the main pass's twin for what the view holds
// and the out-of-view geometry shader over the shadow pass's draws for the rest, and are drawn from there into a second map.
#pragma once

#include "../../src/games/twpharaohdynasties/rt_outside_view_world_gs.h"

namespace campaign_shadow_map {

constexpr UINT MAP_SIDE = 2048;  // a piece's target: D16, a sixteenth of the map's 150 x 150 units
constexpr UINT CORNERS = 8 * 8 * 6;  // a mesh: 8 x 8 cells
using Row = std::array<float, 4>;
using Corner = std::map<std::string, Row>;  // a vertex shader input's semantic and index: its value

// trace_02's sun draw: the camera (b1 c0, c9 to c12, c26) and the baked map's scale, offset and shear (b2 c45 to c47).
constexpr Row CAMERA_POSITION = {217.18213f, 5.8170147f, 218.78352f, 0.f};
constexpr std::array<Row, 4> MAIN_VIEW = {{{0.6712221f, 0.f, 0.f, -145.77744f}, {0.f, 1.046164f, 0.57399184f, -131.66551f},
                                          {0.f, -0.48198274f, 0.87846726f, -190.39246f}, {0.f, -0.48101875f, 0.8767103f, -189.01167f}}};
constexpr float CAMERA_TIME = 81.509f;
constexpr std::array<float, 3> SUN_SCALE = {0.006666667f, 0.006666667f, -0.025f};
constexpr std::array<float, 3> SUN_OFFSET = {0.00024414062f, 0.f, 0.75f};
constexpr std::array<float, 2> SUN_SHEAR = {-0.011646832f, 0.005727723f};
// The piece before the camera (x 187.5 to 225, z 225 to 262.5): its place among the map's quarters.
constexpr std::array<float, 2> PIECE = {5.f, 6.f};
constexpr std::array<Row, 4> SUN_VIEW = {{{8.f * SUN_SCALE[0], 8.f * SUN_SHEAR[0], 0.f, (8.f * SUN_OFFSET[0]) - (2.f * PIECE[0]) - 1.f},
                                         {0.f, -8.f * SUN_SHEAR[1], -8.f * SUN_SCALE[1], 1.f + (2.f * PIECE[1]) - (8.f * SUN_OFFSET[1])},
                                         {0.f, SUN_SCALE[2], 0.f, SUN_OFFSET[2]},
                                         {0.f, 0.f, 0.f, 1.f}}};

enum class Kind : uint8_t { TILE, OWN_MESH, BLENDED, PROP, PLANT };

struct Family {
  const char* shadow;   // the game's vertex shader in the map
  const char* capture;  // the add-on's for its main pass's twin
  bool own_capture;     // ... and in the shadow pass (SceneShader::capture_shader with cascade_world)
  const char* pixel;    // the game's pixel shader that cuts holes; null: solid
  float cut_off;
  Kind kind;
};
constexpr std::array<Family, 6> FAMILIES = {{
    {"0D70D820", "rt_capture_terrain_geom_new", false, nullptr, 0.f, Kind::TILE},
    {"38232691", "rt_capture_terrain_custom", true, nullptr, 0.f, Kind::TILE},
    {"86308DEA", "rt_capture_terrain_global", true, nullptr, 0.f, Kind::OWN_MESH},
    {"C8DA195D", "rt_capture_rigid_terrain_blend", false, nullptr, 0.f, Kind::BLENDED},
    {"83A7A039", "rt_capture_rigid_standard_cut_out", false, "60202AA9", 0.2f, Kind::PROP},
    {"42093D29", "rt_capture_campaign_vegetation", false, "9F6D9081", 0.5f, Kind::PLANT},
}};

// `corners` as the shader's inputs, each 4 floats in its signature's order (Run's one buffer).
static std::vector<float> Stream(const std::vector<char>& code, std::span<const Corner> corners) {
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection));
  if (reflection == nullptr) return {};
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<std::string> inputs;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    if (input.SystemValueType == D3D_NAME_UNDEFINED) inputs.push_back(input.SemanticName + std::to_string(input.SemanticIndex));
  }
  std::vector<float> values;
  for (const Corner& corner : corners) {
    for (const std::string& input : inputs) {
      const auto value = corner.find(input);
      const Row row = (value != corner.end()) ? value->second : Row{};
      values.insert(values.end(), row.begin(), row.end());
    }
  }
  return values;
}

// `vertices` drawn into a new map: its texels.
static std::vector<uint16_t> DrawMap(const std::vector<char>& vertex_code, const std::vector<float>& vertices, ID3D11PixelShader* pixel_shader,
                                     std::span<const ComPtr<ID3D11Buffer>> constants, std::span<const ComPtr<ID3D11ShaderResourceView>> textures,
                                     std::span<const ComPtr<ID3D11ShaderResourceView>> masks) {
  UINT stride = 0;
  const ComPtr<ID3D11InputLayout> layout = InputLayout(vertex_code, &stride);
  ComPtr<ID3D11VertexShader> vertex_shader;
  device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, &vertex_shader);
  const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = static_cast<UINT>(vertices.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA buffer_data = {.pSysMem = vertices.data()};
  ComPtr<ID3D11Buffer> buffer;
  if (!vertices.empty()) device->CreateBuffer(&buffer_desc, &buffer_data, &buffer);
  D3D11_TEXTURE2D_DESC map_desc = {.Width = MAP_SIDE, .Height = MAP_SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D16_UNORM,
                                   .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  ComPtr<ID3D11Texture2D> map;
  ComPtr<ID3D11DepthStencilView> view;
  device->CreateTexture2D(&map_desc, nullptr, &map);
  device->CreateDepthStencilView(map.Get(), nullptr, &view);
  // The traces' state: both faces (cull none).
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> rasterizer;
  device->CreateRasterizerState(&rasterizer_desc, &rasterizer);
  context->ClearState();
  context->ClearDepthStencilView(view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
  context->OMSetRenderTargets(0, nullptr, view.Get());
  const D3D11_VIEWPORT viewport = {.Width = MAP_SIDE, .Height = MAP_SIDE, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(rasterizer.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->IASetInputLayout(layout.Get());
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(0, 1, buffer.GetAddressOf(), &stride, &OFFSET);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader, nullptr, 0);
  for (UINT slot = 0; slot < constants.size(); ++slot) {
    context->VSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
    context->PSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  }
  for (UINT slot = 0; slot < textures.size(); ++slot) context->VSSetShaderResources(slot, 1, textures[slot].GetAddressOf());
  for (UINT slot = 0; slot < masks.size(); ++slot) context->PSSetShaderResources(slot, 1, masks[slot].GetAddressOf());
  if (buffer) context->Draw(static_cast<UINT>(vertices.size() * 4 / stride), 0);
  map_desc.Usage = D3D11_USAGE_STAGING;
  map_desc.BindFlags = 0;
  map_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&map_desc, nullptr, &staging);
  context->CopyResource(staging.Get(), map.Get());
  std::vector<uint16_t> texels(size_t{MAP_SIDE} * MAP_SIDE);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  for (size_t row = 0; row < MAP_SIDE; ++row) {
    std::memcpy(&texels[row * MAP_SIDE], static_cast<const uint8_t*>(mapped.pData) + (row * mapped.RowPitch), size_t{MAP_SIDE} * 2);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

struct Difference {
  size_t texels = 0;   // more than 1 step apart
  size_t outside = 0;  // ... of them where `within` has nothing
  int worst = 0;
  std::array<size_t, 2> first = {};  // the first one's place
};
static Difference Compare(const std::vector<uint16_t>& game, const std::vector<uint16_t>& ours, const std::vector<uint16_t>* within = nullptr) {
  Difference difference;
  for (size_t texel = 0; texel < std::min(game.size(), ours.size()); ++texel) {
    const int apart = std::abs(static_cast<int>(game[texel]) - static_cast<int>(ours[texel]));
    difference.worst = std::max(difference.worst, apart);
    if (apart <= 1) continue;
    if (difference.texels == 0) difference.first = {texel % MAP_SIDE, texel / MAP_SIDE};
    ++difference.texels;
    if (within != nullptr && (*within)[texel] == UINT16_MAX) ++difference.outside;
  }
  if (game.empty() || game.size() != ours.size()) difference.texels = SIZE_MAX;
  return difference;
}

// The meshes of a family: 5 x 5 of 8 units about 1/7 over each other, hilly, over the piece and across its edges.
static std::vector<std::vector<Corner>> Meshes(Kind kind, UINT mask_side) {
  constexpr int COUNT = 5;
  constexpr float SIDE = 8.f;
  std::vector<std::vector<Corner>> meshes;
  for (int mesh = 0; mesh < COUNT * COUNT; ++mesh) {
    const float x = 189.f + (static_cast<float>(mesh % COUNT) * 7.f);
    const float z = 228.f + (static_cast<float>(mesh / COUNT) * 7.f);
    auto& corners = meshes.emplace_back();
    for (UINT index = 0; index < CORNERS; ++index) {
      const UINT cell = index / 6;
      const UINT corner = index % 6;
      const float along = (static_cast<float>((cell % 8) + ((corner == 1 || corner == 4 || corner == 5) ? 1 : 0)) / 8.f) - 0.5f;
      const float across = (static_cast<float>((cell / 8) + ((corner == 2 || corner == 3 || corner == 5) ? 1 : 0)) / 8.f) - 0.5f;
      const float height = 0.6f + (0.5f * std::sin((along * 9.f) + static_cast<float>(mesh))) + (0.4f * std::cos(across * 7.f));
      // One texel of the mask for a whole triangle, at its middle: no edge of a hole runs through a triangle, where the captured UV's half
      // floats would move it.
      const UINT texel = (index / 3 * 7) + static_cast<UINT>(mesh);
      const float u = (static_cast<float>(texel % mask_side) + 0.5f) / static_cast<float>(mask_side);
      const float v = (static_cast<float>(texel / mask_side % mask_side) + 0.5f) / static_cast<float>(mask_side);
      Corner values;
      switch (kind) {
        case Kind::OWN_MESH:
          values["POSITION0"] = {x + (along * SIDE), height, (z + (across * SIDE)) / 1.15476f, 1.f};
          break;
        case Kind::PLANT:
          // Placed by POSITION1 (x, z) and POSITION2 (height, turn, scale, fade), its UV in two w, the wind's hold in COLOR0.w.
          values["POSITION0"] = {along * SIDE, height, across * SIDE, u};
          values["NORMAL0"] = {0.f, 1.f, 0.f, v};
          values["COLOR0"] = {0.f, 0.f, 0.f, 0.5f + along};
          values["POSITION1"] = {x, z, 0.f, 0.f};
          values["POSITION2"] = {0.2f, static_cast<float>(mesh), 1.f, 1.f};
          break;
        default:
          values["POSITION0"] = {along, height, across, 1.f};
          values["TEXCOORD0"] = {u, v, 0.f, 0.f};
          values["COLOR0"] = {0.4f, 0.f, 0.f, 0.f};
          values["POSITION1"] = {SIDE, 0.f, 0.f, x};
          values["POSITION2"] = {0.f, 1.f, 0.f, 0.1f};
          values["POSITION3"] = {0.f, 0.f, SIDE, z};
          values["POSITION4"] = {(mesh % 2 == 0) ? 1.f : 0.f, 0.f, 0.f, 0.f};  // C8DA195D: laid on the height map
          break;
      }
      corners.push_back(std::move(values));
    }
  }
  return meshes;
}

static bool OutOfView(const float* triangle) {
  std::array<bool, 6> outside;
  outside.fill(true);
  for (size_t corner = 0; corner < 3; ++corner) {
    std::array<float, 4> clip;
    for (size_t row = 0; row < 4; ++row) {
      const Row& plane = MAIN_VIEW[row];
      const float* world = triangle + (corner * 4);
      clip[row] = (world[0] * plane[0]) + (world[1] * plane[1]) + (world[2] * plane[2]) + plane[3];
    }
    const std::array<bool, 6> beyond = {clip[3] <= 0.f, clip[0] > clip[3], clip[0] < -clip[3], clip[1] > clip[3], clip[1] < -clip[3], clip[2] > clip[3]};
    for (size_t side = 0; side < outside.size(); ++side) outside[side] = outside[side] && beyond[side];
  }
  return std::ranges::any_of(outside, [](bool side) { return side; });
}

static void Test(const std::string& game_folder, const std::string& troy_built_folder) {
  if (troy_built_folder.empty()) {
    std::printf("18 Troy's campaign far shadow map: NOT RUN (no folder of Troy's built csos given)\n");
    return;
  }
  // The captured corners into the map: the world position by the map's own rows, the holes by the UV's two half floats.
  constexpr char SOURCE[] =
      "cbuffer Sun : register(b0) { float4 rows[13]; float4 cut_off; }\n"
      "Texture2D<float4> mask : register(t0);\n"
      "SamplerState mask_sampler : register(s0);\n"
      "void vertex_main(float4 world : POSITION, out float2 uv : TEXCOORD0, out float4 position : SV_Position) {\n"
      "  const float4 place = float4(world.xyz, 1);\n"
      "  uv = f16tof32(uint2(asuint(world.w) & 0xFFFF, asuint(world.w) >> 16));\n"
      "  position = float4(dot(place, rows[9]), dot(place, rows[10]), dot(place, rows[11]), dot(place, rows[12]));\n"
      "}\n"
      "void pixel_main(float2 uv : TEXCOORD0) { if (mask.Sample(mask_sampler, uv).w < cut_off.x) discard; }\n";
  const auto compile = [&](const char* entry, const char* target) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, entry, target, 0, 0, &code, &errors);
    CHECK(code != nullptr, "%s: %s", entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    const auto* bytes = code ? static_cast<const char*>(code->GetBufferPointer()) : nullptr;
    return code ? std::vector<char>(bytes, bytes + code->GetBufferSize()) : std::vector<char>{};
  };
  const auto world_code = compile("vertex_main", "vs_5_0");
  const auto cut_code = compile("pixel_main", "ps_5_0");
  if (world_code.empty() || cut_code.empty()) return;
  ComPtr<ID3D11PixelShader> cut_shader;
  device->CreatePixelShader(cut_code.data(), cut_code.size(), nullptr, &cut_shader);

  constexpr UINT MASK_SIDE = 8;
  const auto mask = MadeTexture(MASK_SIDE, 4, [](UINT x, UINT y, UINT) { return ((x * 5) + (y * 3)) % 3 == 0 ? 0.f : 1.f; });
  const auto no_dither = FlatTexture(0.f);
  const auto heights = MadeTexture(64, 4, [](UINT x, UINT y, UINT) { return 0.5f + (0.25f * std::sin(static_cast<float>(x) * 0.7f)) + (0.25f * std::cos(static_cast<float>(y) * 0.9f)); });
  const auto camera = [](const std::array<Row, 4>& rows, size_t first_row = 9) {
    std::array<Row, 49> values = {};
    values[0] = CAMERA_POSITION;
    std::ranges::copy(rows, values.begin() + static_cast<ptrdiff_t>(first_row));
    values[26][0] = CAMERA_TIME;
    return ConstantBuffer(values.data(), sizeof(values));
  };
  const auto sun_camera = camera(SUN_VIEW);
  const auto main_camera = camera(MAIN_VIEW);
  const auto outside_camera = camera(MAIN_VIEW, 10);  // rt_core's for the out-of-view geometry shaders
  // vs_height_map_cb: the map's and the mesh's height scales, its offset, the world's size and the UV's offset; ps_height_map_cb's c15: the place.
  std::array<Row, 8> height_values = {};
  height_values[0] = {1.5f, 0.8f, 0.3f, 0.f};
  height_values[1] = {400.f, 400.f, 0.001f, 0.f};
  const auto height_constants = ConstantBuffer(height_values.data(), sizeof(height_values));
  const std::array<Row, 21> place_values = {};
  const auto place_constants = ConstantBuffer(place_values.data(), sizeof(place_values));
  // cb_environment: the wind's direction and vector, its gust, reach, sideways and upward strength.
  std::array<Row, 5> wind_values = {};
  wind_values[0] = {0.8f, 0.6f, 0.8f, 0.6f};
  wind_values[1] = {0.f, 0.3f, 0.5f, 0.4f};
  const auto wind_constants = ConstantBuffer(wind_values.data(), sizeof(wind_values));

  for (const Family& family : FAMILIES) {
    const auto game = ReadFile(game_folder + "\\..\\..\\dump_shader_twtroy_pack\\cso\\0x" + family.shadow + ".vs_5_0.cso");
    const auto capture = ReadFile(troy_built_folder + "\\" + family.capture + ".cso");
    CHECK(!game.empty() && !capture.empty(), "campaign map %s: the game's cso (%zu bytes) and %s (%zu)", family.shadow, game.size(), family.capture, capture.size());
    if (game.empty() || capture.empty()) continue;
    ComPtr<ID3D11PixelShader> game_pixel;
    if (family.pixel != nullptr) {
      const auto pixel = ReadFile(game_folder + "\\..\\..\\dump_shader_twtroy_pack\\cso\\0x" + family.pixel + ".ps_5_0.cso");
      if (!pixel.empty()) device->CreatePixelShader(pixel.data(), pixel.size(), nullptr, &game_pixel);
      CHECK(game_pixel != nullptr, "campaign map %s: its pixel shader %s", family.shadow, family.pixel);
    }
    // The shadow pass's own constants and height map, and its main pass's twin's (4D3FD8F9: at b3, b4 and t1).
    std::vector<ComPtr<ID3D11Buffer>> shadow_constants = {sun_camera, (family.kind == Kind::PLANT) ? wind_constants : height_constants, place_constants};
    std::vector<ComPtr<ID3D11Buffer>> main_constants = shadow_constants;
    std::vector<ComPtr<ID3D11ShaderResourceView>> shadow_textures = {heights};
    std::vector<ComPtr<ID3D11ShaderResourceView>> main_textures = shadow_textures;
    if (family.kind == Kind::BLENDED || family.kind == Kind::PROP) {
      main_constants = {main_camera, place_constants, place_constants, height_constants, place_constants};
      main_textures = {nullptr, heights};
    }
    main_constants[0] = main_camera;

    const auto meshes = Meshes(family.kind, MASK_SIDE);
    std::vector<float> game_vertices;
    std::vector<float> kept_vertices;
    std::vector<std::vector<float>> captured;  // a mesh's corners in the rays by its main pass; none: not in the view
    std::vector<std::vector<float>> kept;      // ... by the out-of-view geometry shader
    size_t across = 0;
    for (const auto& corners : meshes) {
      const auto game_stream = Stream(game, corners);
      game_vertices.insert(game_vertices.end(), game_stream.begin(), game_stream.end());
      const auto capture_stream = Stream(capture, corners);
      auto world = StreamOut(capture, "TEXCOORD", capture_stream, main_constants, 0, main_textures);
      size_t out = 0;
      for (size_t triangle = 0; triangle + 12 <= world.size(); triangle += 12) out += OutOfView(&world[triangle]) ? 1 : 0;
      // The game leaves a mesh out of its main pass that lies wholly out of the view.
      if (out == world.size() / 12) world.clear();
      across += (out != 0 && !world.empty()) ? 1 : 0;
      captured.push_back(std::move(world));
      kept.push_back(StreamOutThrough(family.own_capture ? capture : game,
                                      (family.pixel != nullptr) ? std::span<const uint8_t>(__rt_outside_view_world_uv) : std::span<const uint8_t>(__rt_outside_view_world),
                                      family.own_capture ? capture_stream : game_stream, shadow_constants, outside_camera.Get(), shadow_textures));
      CHECK(kept.back().size() == size_t{CORNERS} * 4, "campaign map %s: %zu floats kept", family.shadow, kept.back().size());
    }
    const auto in_view = static_cast<size_t>(std::ranges::count_if(captured, [](const auto& world) { return !world.empty(); }));
    CHECK(in_view > across && across > 0 && in_view < meshes.size(), "campaign map %s: %zu of %zu meshes in the view, %zu across its edge", family.shadow, in_view,
          meshes.size(), across);

    std::array<Row, 14> draw_values = {};
    std::ranges::copy(SUN_VIEW, draw_values.begin() + 9);
    draw_values[13][0] = family.cut_off;
    const std::array<ComPtr<ID3D11Buffer>, 1> draw_constants = {ConstantBuffer(draw_values.data(), sizeof(draw_values))};
    const std::array<ComPtr<ID3D11ShaderResourceView>, 2> masks = {mask, no_dither};
    const auto map_of_game = [&](const std::vector<float>& vertices) { return DrawMap(game, vertices, game_pixel.Get(), shadow_constants, shadow_textures, masks); };
    // The captures' map: `left_out`, a mesh the out-of-view capture misses (none: SIZE_MAX), `hills` its row, `holes` the mask.
    const auto map_of_rays = [&](size_t left_out, bool hills, bool holes) {
      std::vector<float> vertices;
      for (size_t mesh = 0; mesh < meshes.size(); ++mesh) {
        vertices.insert(vertices.end(), captured[mesh].begin(), captured[mesh].end());
        if (hills && mesh != left_out) vertices.insert(vertices.end(), kept[mesh].begin(), kept[mesh].end());
      }
      return DrawMap(world_code, vertices, (holes && family.pixel != nullptr) ? cut_shader.Get() : nullptr, draw_constants, {}, masks);
    };
    const auto map = map_of_game(game_vertices);
    const auto covered = static_cast<size_t>(std::ranges::count_if(map, [](uint16_t texel) { return texel != UINT16_MAX; }));
    CHECK(covered > map.size() / 3, "campaign map %s: %zu texels drawn", family.shadow, covered);
    const Difference same = Compare(map, map_of_rays(SIZE_MAX, true, true));
    CHECK(same.texels == 0, "campaign map %s: %zu of %zu texels more than 1 step apart (the worst %d, the first at %zu, %zu)", family.shadow, same.texels, covered,
          same.worst, same.first[0], same.first[1]);
    // Planted fault 1: the first mesh out of the view missing: seen, and only in its own shadow.
    const size_t missing = static_cast<size_t>(std::ranges::find_if(captured, [](const auto& world) { return world.empty(); }) - captured.begin());
    Difference hole;
    if (missing < meshes.size()) {
      const auto own_shadow = map_of_game(Stream(game, meshes[missing]));
      hole = Compare(map, map_of_rays(missing, true, true), &own_shadow);
    }
    CHECK(hole.texels > 1000 && hole.outside == 0, "campaign map %s: PLANTED FAULT a missing mesh: %zu texels, %zu of them outside its shadow", family.shadow,
          hole.texels, hole.outside);
    // Planted fault 2: the row out of the view ignored (the main pass's captures alone).
    const Difference no_row = Compare(map, map_of_rays(SIZE_MAX, false, true));
    CHECK(no_row.texels > 1000, "campaign map %s: PLANTED FAULT the main pass's captures alone: %zu texels", family.shadow, no_row.texels);
    size_t solid = 0;
    if (family.pixel != nullptr) {
      solid = Compare(map, map_of_rays(SIZE_MAX, true, false)).texels;
      CHECK(solid > 1000, "campaign map %s: PLANTED FAULT no holes: %zu texels", family.shadow, solid);
    }
    std::printf("18 Troy %s: %zu meshes in the view (%zu across its edge), %zu out of it: %zu of %zu texels of the game's map more than 1 step off (worst %d); "
                "PLANTED FAULTS a mesh missing %zu texels (%zu outside its shadow), the main pass's captures alone %zu, no holes %zu\n",
                family.shadow, in_view, across, meshes.size() - in_view, same.texels, covered, same.worst, hole.texels, hole.outside, no_row.texels, solid);
  }
}

}  // namespace campaign_shadow_map
