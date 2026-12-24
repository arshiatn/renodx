// The far soldiers' cards' own motion (R-2654: object_motion.hpp MotionKind::SPRITE, motion_draw_imposter.hlsli) through the add-on's own
// code, 3840 x 2160, both builds of the game's vertex shader (0x1B9E7692, 0xE42AE09F) and its pixel shader (0xACAE1C55). Included by tests.cpp.
//   T-CARDS (part "cards") 100 made cards (standing, fallen, mirrored) 190 to 900 m away, a third of them at rest, in two draws, named by a table as the
//          engine plugin makes it; at the world's origin, 300 m and 1 km from it, the camera still, moving and turning 1 degree in a frame.
//          Truth in double, by this test's own card. Bars, written down before the first run: every corner on the screen known and within
//          1e-3 px of the truth; at rest under an eye that stands no motion of its own (the camera's, exactly 0 under a still one), else none so;
//          a new man, a camera cut, a frame without a table, a place one bit off: not known, and the camera's motion; before the plugin's first table the draw stays the game's; the trace's
//          lines count the cards asked for, left to the game, fallen, named and known; targets, depth and stencil the game's bits.
//          Every drawn pixel of targets 6 and 7: the motion within 1e-2 px, the word, the depth as its readers compare it.
//          CONTROLS, each must fail: the movement's sign turned; (run.ps1's cards_table_late) the table uploaded a frame late; (cards_no_depth_target)
//          the depth beside the motion not bound.
//   T-CARDS, recorded (part "cards_take", only when named: <the take's folder>) the cards of the first two frames of a "draws" take: the same
//          bars, their table made of their own places (a recording holds none: whether the plugin's places are the cards' to the bit shows the
//          trace's line in the game alone); every output of the vertex shader and the picture the game's bits.
//          COST: the draws by D3D11 timestamps, a report without a bar.
#pragma once

#include <nlohmann/json.hpp>

namespace cards {

using sea::Double2;
using sea::Double3;
using DirectX::PackedVector::HALF;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
namespace plugin = twattila::attila64_plugin;

static const std::array<Row, 2> ROWS = {{{"imposter_sm3", "vs_4_0", 0x1B9E7692, om::MotionKind::SPRITE}, {"imposter_sm41", "vs_4_1", 0xE42AE09F, om::MotionKind::SPRITE}}};
constexpr double PIXEL_BAR = 1e-3;
constexpr uint32_t CARD_INDICES = 6;

// The game's vertex: a corner of a card.
struct Corner {
  std::array<float, 3> place;  // the soldier's, the upper corners' y by the card's height more
  float turn;
  std::array<HALF, 4> frame;   // w below 0: fallen
  std::array<HALF, 4> size;    // z: along the card's side
  std::array<HALF, 4> fallen;  // y: along the side, z: down, w: up
  std::array<HALF, 4> colour;
  std::array<HALF, 2> other;
  std::array<HALF, 2> uv;
};
static_assert(sizeof(Corner) == 56);
constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 7> ELEMENTS = {{{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                               {"POSITION", 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                               {"POSITION", 2, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                               {"TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                               {"TEXCOORD", 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                               {"TEXCOORD", 2, DXGI_FORMAT_R16G16_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                               {"TEXCOORD", 3, DXGI_FORMAT_R16G16_FLOAT, 0, 52, D3D11_INPUT_PER_VERTEX_DATA, 0}}};

// A frame's cards as the game draws them, and who they are.
struct Man {
  std::array<float, 2> place;  // x and z, as in his corners
  std::array<float, 3> move;   // last frame's less this one's
  bool known;
};
struct Scene {
  struct Draw {
    uint32_t first_index;
    uint32_t index_count;
    UINT vertex_offset;  // bytes
    ComPtr<ID3D11ShaderResourceView> picture;
    ComPtr<ID3D11Buffer> colorimetry;
  };
  std::vector<uint8_t> vertices;
  std::vector<uint16_t> indices;
  std::vector<Draw> draws;
  std::vector<Man> men;
  std::array<float, 36 * 4> camera = {};  // a recorded frame's b0
  // The draw's corners, one an index.
  [[nodiscard]] std::vector<Corner> Corners(const Draw& draw) const {
    std::vector<Corner> corners(draw.index_count);
    for (uint32_t at = 0; at < draw.index_count; ++at) {
      std::memcpy(&corners[at], &vertices[draw.vertex_offset + (indices[draw.first_index + at] * sizeof(Corner))], sizeof(Corner));
    }
    return corners;
  }
};

// Where a card's corner stands, in double: at the soldier's place, upright, its side across the way to the eye (as short as that way is level).
static Double3 CornerAt(const Corner& corner, const Double3& place, const Double3& eye) {
  const Double3 to_eye = {eye[0] - place[0], eye[1] - place[1], eye[2] - place[2]};
  const double length = std::sqrt((to_eye[0] * to_eye[0]) + (to_eye[1] * to_eye[1]) + (to_eye[2] * to_eye[2]));
  const Double2 side = {-to_eye[2] / length, to_eye[0] / length};
  double along = XMConvertHalfToFloat(corner.size[2]);
  double up = XMConvertHalfToFloat(corner.fallen[3]);
  if (XMConvertHalfToFloat(corner.frame[3]) < 0.f) {
    along += XMConvertHalfToFloat(corner.fallen[1]);
    up -= XMConvertHalfToFloat(corner.fallen[2]);
  }
  return {place[0] + (side[0] * along), place[1] + up, place[2] + (side[1] * along)};
}

static Host MakeCardHost(const Row& row, std::vector<Change> changes = {}) {
  Host host;
  host.draw_code = CompileFile("motion_draw_" + row.name + "_past." + row.profile, &changes);
  host.redraw_pixel_code = CompileFile("motion_wind_past.ps_5_0");
  host.past_code = CompileFile("motion_past.cs_5_0");
  for (const Change& change : changes) Require(change.found != 0, ("a control's text not found: " + change.from).c_str());
  host.game_code = Load(dump_folder + std::format("\\0x{:08X}.{}.cso", row.hash, row.profile));
  constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 2> MOTIONS = {{{.SemanticName = "MOTION", .SemanticIndex = 0, .ComponentCount = 4},
                                                                  {.SemanticName = "MOTION", .SemanticIndex = 1, .ComponentCount = 4}}};
  constexpr UINT STRIDE = 32;
  Require(!host.game_code.empty() && SUCCEEDED(device->CreateVertexShader(host.game_code.data(), host.game_code.size(), nullptr, host.game_shader.GetAddressOf()))
              && SUCCEEDED(device->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), host.game_code.data(), host.game_code.size(), host.layout.GetAddressOf()))
              && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(host.draw_code.data(), host.draw_code.size(), MOTIONS.data(), static_cast<UINT>(MOTIONS.size()), &STRIDE, 1,
                                                                        D3D11_SO_NO_RASTERIZED_STREAM, nullptr, host.motions_out.GetAddressOf())),
          "the cards' shaders");
  return host;
}

// A traced frame asks the command list for ReShade's tracked state: this one has none.
struct TracedList : mock::CommandList {
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
};
static TracedList traced_list;

struct Rig {
  std::vector<uint8_t> pixel_code;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11DepthStencilState> depth;
  std::array<std::vector<uint8_t>, 5> pass_codes;
  ComPtr<ID3D11Buffer> vertices;
  ComPtr<ID3D11Buffer> indices;

  Rig() {
    traced_list.owner = &mock_device;
    traced_list.native = context;
    pixel_code = Load(dump_folder + "\\0xACAE1C55.ps_4_0.cso");
    // The game's: linear, clamped; less or equal, the stencil replaced.
    constexpr D3D11_SAMPLER_DESC SAMPLER = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                            .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1};
    constexpr D3D11_DEPTH_STENCILOP_DESC REPLACE = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
    constexpr D3D11_DEPTH_STENCIL_DESC DEPTH = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL, .StencilEnable = TRUE,
                                                .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF, .FrontFace = REPLACE, .BackFace = REPLACE};
    Require(!pixel_code.empty() && SUCCEEDED(device->CreatePixelShader(pixel_code.data(), pixel_code.size(), nullptr, pixel_shader.GetAddressOf()))
                && SUCCEEDED(device->CreateSamplerState(&SAMPLER, sampler.GetAddressOf())) && SUCCEEDED(device->CreateDepthStencilState(&DEPTH, depth.GetAddressOf())),
            "the cards' states");
    constexpr std::array<const char*, 5> PASSES = {"soldier_lists.cs_5_0", "soldier_past.cs_5_0", "soldier_corners.cs_5_0", "soldier_pixels.cs_5_0",
                                                   "soldier_pixels_depth.cs_5_0"};
    std::ranges::transform(PASSES, pass_codes.begin(), [](const char* name) { return CompileFile(name); });
  }

  // The add-on on this host, as the game's device gives it its input layout.
  void Install(Host* host, const Row& row) const {
    Start(host, row);
    om::internal::make_view.store(&sea::SeaView);
    sea::view_render = {WIDTH, HEIGHT};
    om::internal::state.shaders.soldiers = twattila::soldier_motion::GeometryNumbers{
        .passes = {.lists = pass_codes[0], .past = pass_codes[1], .corners = pass_codes[2], .pixels = pass_codes[3], .pixels_depth = pass_codes[4]}};
    om::internal::pixel_shaders.shaders[reinterpret_cast<uint64_t>(pixel_shader.Get())] = {.code = pixel_code};
    std::vector<reshade::api::input_element> elements;
    for (const auto& element : ELEMENTS) {
      elements.push_back({.semantic = element.SemanticName, .semantic_index = element.SemanticIndex, .format = static_cast<reshade::api::format>(element.Format),
                          .buffer_binding = element.InputSlot, .offset = element.AlignedByteOffset});
    }
    const reshade::api::pipeline_subobject said = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = static_cast<uint32_t>(elements.size()), .data = elements.data()};
    om::internal::OnInitInputLayout(&mock_device, {}, 1, &said, {reinterpret_cast<uint64_t>(host->layout.Get())});
  }

  void Write(const Scene& scene) {
    vertices = MakeBuffer(static_cast<UINT>(scene.vertices.size()), D3D11_BIND_VERTEX_BUFFER, scene.vertices.data(), D3D11_USAGE_IMMUTABLE);
    indices = MakeBuffer(static_cast<UINT>(scene.indices.size() * 2), D3D11_BIND_INDEX_BUFFER, scene.indices.data(), D3D11_USAGE_IMMUTABLE);
  }

  void Bind(const Host& host, const Scene::Draw& draw) const {
    BindGame(host, nullptr, nullptr, depth.Get());
    constexpr UINT STRIDE = sizeof(Corner);
    context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &draw.vertex_offset);
    context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, draw.picture.GetAddressOf());
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    const std::array<ID3D11Buffer*, 2> constants = {camera_constants.Get(), draw.colorimetry.Get()};
    context->PSSetConstantBuffers(0, 2, constants.data());
    context->OMSetDepthStencilState(depth.Get(), 1);
    om::internal::ForgetKeptSlots();
  }

  static bool AskMotion(const Host& host, const Scene::Draw& draw) {
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments> command = {
        .cmd_list = &traced_list, .arguments = {.index_count = draw.index_count, .instance_count = 1, .first_index = draw.first_index}, .callback_data = host.rows.data()};
    bool draw_again = false;
    return om::internal::DrawObjectMotion(command, &draw_again);
  }

  // `bytes` a corner of every draw through `out` with what `bind` leaves bound, a corner an index.
  static std::vector<uint8_t> Stream(const Scene& scene, ID3D11GeometryShader* out, UINT bytes, const std::function<void(const Scene::Draw&)>& bind) {
    UINT count = 0;
    for (const auto& draw : scene.draws) count += draw.index_count;
    const auto target = MakeBuffer(count * bytes, D3D11_BIND_STREAM_OUTPUT);
    UINT start = 0;
    for (const auto& draw : scene.draws) {
      bind(draw);
      context->GSSetShader(out, nullptr, 0);
      context->SOSetTargets(1, target.GetAddressOf(), &start);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
      context->DrawIndexed(draw.index_count, draw.first_index, 0);
      context->SOSetTargets(0, nullptr, nullptr);
      context->GSSetShader(nullptr, nullptr, 0);
      start = UINT_MAX;  // behind the last draw's
    }
    return ReadBuffer(target.Get(), count * bytes);
  }
};

// The plugin's table of a scene's men (soldier_id.hpp), its frame `table_frame`.
static void HandTableOver(const Scene& scene, uint32_t table_frame, bool one_bit_off = false) {
  constexpr uint32_t SLOTS = 4096;
  std::vector<plugin::SoldierKeySlot> keys(SLOTS);
  std::vector<std::array<float, 4>> moves;
  for (const Man& man : scene.men) {
    std::array<uint32_t, 12> words = {plugin::SoldierKeyWord(std::bit_cast<uint32_t>(man.place[0]) ^ (one_bit_off && moves.empty() ? 1u : 0u)),
                                      plugin::SoldierKeyWord(std::bit_cast<uint32_t>(man.place[1])), plugin::SOLDIER_SPRITE_WORD};
    const plugin::SoldierKey key = plugin::SoldierKeyOf(words.data());
    moves.push_back({man.move[0], man.move[1], man.move[2], (man.known ? 1.f : 0.f)});
    uint32_t place = key.low & (SLOTS - 1);
    for (uint32_t probe = 1; keys[place].frame != 0; ++probe) {
      Require(probe != plugin::SOLDIER_KEY_PROBES, "room in the table");
      place = (place + probe) & (SLOTS - 1);
    }
    keys[place] = {.key_low = key.low, .key_high_frame = plugin::SoldierKeyHighFrame(key, table_frame), .who = static_cast<uint32_t>(moves.size()), .frame = table_frame};
  }
  om::SetSoldierKeys(table_frame, keys, moves);
}

constexpr std::string_view MORE_LINE = "object motion cards, more: ";

struct Verdict {
  size_t corners = 0;
  size_t known = 0;
  size_t wrongly_known = 0;  // of men the table does not know
  size_t judged = 0;         // on the screen in both frames
  size_t off = 0;
  size_t at_rest = 0;        // no motion of their own: the camera's
  double worst = 0.0;
  size_t games = 0;          // draws the add-on left alone
  std::string trace;
  std::string more;  // the trace's second line
  std::string left;  // the same of the frame before the plugin's first table
  [[nodiscard]] std::string Text() const {
    return std::format("{} corners, {} known ({} wrongly), {} judged: {} off, worst {:.6f} px; {} at rest; {} draws left alone; {}; {}", corners, known, wrongly_known, judged, off, worst, at_rest, games, trace, more);
  }
};

struct Arm {
  bool table = true;
  bool cut = false;
  bool one_bit_off = false;
};

// Two frames of cards behind one the plugin has not handed a table over for; the last one judged. `begin` sets a frame's camera and time.
static Verdict Judge(Host* host, const Row& row, Rig* rig, const std::array<Scene, 2>& scenes, const std::function<void(size_t)>& begin, const Arm& arm = {}) {
  rig->Install(host, row);
  Verdict verdict;
  std::vector<uint8_t> streamed;
  std::array<Double3, 2> eyes = {};
  for (const int frame : {-1, 0, 1}) {
    const auto at = static_cast<size_t>(std::max(frame, 0));
    const Scene& scene = scenes[at];
    om::ClearMotionTargets();
    cut_told = arm.cut && frame == 1;
    camera_cut = false;
    begin(at);
    std::ranges::copy(sea::view_eye, eyes[at].begin());
    rig->Write(scene);
    if (frame == 0 || (frame == 1 && arm.table)) HandTableOver(scene, static_cast<uint32_t>(frame + 7), arm.one_bit_off && frame == 1);
    auto& trace = twattila::frame_trace::internal::state;
    trace.text.clear();
    trace.lines = 0;
    trace.tracing.store(frame != 0);
    if (frame == -1) {
      // No table yet: the draw is the game's, nothing of ours bound.
      for (const auto& draw : scene.draws) {
        rig->Bind(*host, draw);
        const bool drawn = Rig::AskMotion(*host, draw);
        ComPtr<ID3D11VertexShader> vertex_shader;
        context->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
        verdict.games += (!drawn && vertex_shader == host->game_shader ? 1u : 0u);
      }
    } else {
      streamed = Rig::Stream(scene, host->motions_out.Get(), 32, [&](const Scene::Draw& draw) {
        rig->Bind(*host, draw);
        Require(Rig::AskMotion(*host, draw), "a cards' draw");
      });
    }
    EndFrame();
    trace.tracing.store(false);
    const auto line_of = [&](std::string_view words) {
      const size_t line = trace.text.find(words);
      return (line == std::string::npos ? std::string("no line") : trace.text.substr(line, trace.text.find('\n', line) - line));
    };
    if (frame == 1) {
      verdict.trace = line_of("object motion cards:");
      verdict.more = line_of(MORE_LINE);
    } else if (frame == -1) {
      verdict.left = line_of(MORE_LINE);
    }
  }
  std::map<std::array<float, 2>, const Man*> men;
  for (const Man& man : scenes[1].men) men[man.place] = &man;
  size_t first = 0;
  for (const auto& draw : scenes[1].draws) {
    for (const Corner& corner : scenes[1].Corners(draw)) {
      std::array<float, 8> motion = {};
      std::memcpy(motion.data(), &streamed[first++ * sizeof(motion)], sizeof(motion));
      const Man& man = *men.at({corner.place[0], corner.place[2]});
      const Double3 place = {corner.place[0], corner.place[1], corner.place[2]};
      const bool known = motion[2] >= 0.f;
      const bool at_rest = motion[2] == 0.f;
      verdict.at_rest += (at_rest ? 1u : 0u);
      ++verdict.corners;
      verdict.known += (known ? 1u : 0u);
      verdict.wrongly_known += (known && !man.known ? 1u : 0u);
      const Double3 before = (known ? CornerAt(corner, {place[0] + man.move[0], place[1] + man.move[1], place[2] + man.move[2]}, eyes[0]) : CornerAt(corner, place, eyes[1]));
      const Double3 now = CornerAt(corner, place, eyes[1]);
      const auto seen = [](const Matrix& camera, const Double3& at) {
        const auto pixel = sea::Pixel(camera, at);
        return sea::Clip(camera, at)[3] > 0.0 && std::abs(pixel[0]) <= WIDTH / 2.0 && std::abs(pixel[1]) <= HEIGHT / 2.0;
      };
      if (!seen(camera_now, now) || !seen(camera_before, before)) continue;
      ++verdict.judged;
      const auto from = sea::Pixel(camera_now, now);
      const auto to = sea::Pixel(camera_before, before);
      // At rest: what the camera's motion is where the corner stands.
      const auto stood = sea::Pixel(camera_before, now);
      const Double2 ours = (at_rest ? Double2{stood[0] - from[0], stood[1] - from[1]} : Double2{(double{motion[4]} / motion[7]) - (double{motion[0]} / motion[3]), (double{motion[5]} / motion[7]) - (double{motion[1]} / motion[3])});
      const double off = std::max(std::abs(ours[0] - (to[0] - from[0])), std::abs(ours[1] - (to[1] - from[1])));
      verdict.off += (off <= PIXEL_BAR ? 0u : 1u);
      verdict.worst = std::max(verdict.worst, off);
    }
  }
  return verdict;
}

static std::string TraceLine(size_t drawn, size_t named, size_t known) {
  return std::format("object motion cards: {} drawn, {} named, {} known (0 in draws not read)", drawn, named, known);
}

// What targets 6 and 7 hold after a scene's draws, every drawn pixel against the triangle it shows, in double: the pixel shader's half of the
// motion, its targets and its depth, which the streamed corners do not see. Bars: T-FAR's 1e-2 px; the readers' depth (motion.hlsli MotionDepthMatches).
struct PixelVerdict {
  size_t judged = 0;
  size_t off = 0;      // the motion, the word or the stored depth
  size_t unfound = 0;  // no triangle at that depth there: an edge
  std::array<size_t, 3> words = {};  // none of its own, not known, known
  double worst = 0.0;
  [[nodiscard]] bool Good() const { return judged != 0 && off == 0 && unfound * 1000 <= judged && words[0] != 0 && words[2] != 0; }
  [[nodiscard]] std::string Text() const {
    return std::format("{} pixels judged: {} off, worst {:.6f} px; {} at rest, {} not known, {} known; {} of no triangle", judged, off, worst, words[0], words[1], words[2], unfound);
  }
};

static PixelVerdict JudgePixels(const Scene& scene, const std::array<Double3, 2>& eyes, const std::vector<uint8_t>& depth_stencil) {
  constexpr double MOTION_BAR = 1e-2;
  constexpr double DEPTH_BAR = 3.999358e-6;
  constexpr double DEPTH_STEPS = 16777215.0;
  constexpr double OUTSIDE = 0.01;  // pixels: the raster's corners lie on 1 / 256
  // How far the game's own depth of a corner may lie from the exact one: its z and w are sums of four products in 32-bit floats, each off by at
  // most four roundings of the parts' sizes (Higham, Accuracy and Stability of Numerical Algorithms, 3.1). 1 km from the origin that is a few 1e-5 at 15 m.
  const auto depth_error = [](const Double3& world, const std::array<double, 4>& clip) {
    constexpr double ROUNDINGS = 4.0 * 0x1p-24;
    const auto size = [&](size_t row) {
      return std::abs(camera_now[row * 4] * world[0]) + std::abs(camera_now[(row * 4) + 1] * world[1]) + std::abs(camera_now[(row * 4) + 2] * world[2]) + std::abs(double{camera_now[(row * 4) + 3]});
    };
    return ROUNDINGS * (size(2) + (std::abs(clip[2] / clip[3]) * size(3))) / std::abs(clip[3]);
  };
  // The triangle that fits a pixel best, of those at its depth (two men of a rank lie at one, far away).
  struct Fit {
    double off = std::numeric_limits<double>::infinity();
    bool found = false;
    bool good = false;
  };
  Require(om::internal::state.objects.drawn_motion_format == DXGI_FORMAT_R32G32_FLOAT, "the motion in whole floats");
  const auto motions = ReadTexture(om::internal::state.objects.drawn_motion.Get(), 8);
  const auto depths = ReadTexture(om::internal::state.objects.drawn_depth.Get(), 4);
  const auto drawn_depth = [&](size_t pixel) {
    uint32_t texel = 0;
    std::memcpy(&texel, &depth_stencil[pixel * 4], sizeof(texel));
    return static_cast<double>(texel & 0xFFFFFFu) / DEPTH_STEPS;
  };
  // Where the picture's middle is on the screen: the jitter moves what is drawn, not the motion.
  const Double2 middle = {(0.5 * WIDTH) + (0.5 * WIDTH * camera_jitter[0]), (0.5 * HEIGHT) - (0.5 * HEIGHT * camera_jitter[1])};
  std::map<std::array<float, 2>, const Man*> men;
  for (const Man& man : scene.men) men[man.place] = &man;
  std::vector<Fit> fits(size_t{WIDTH} * HEIGHT);
  const auto word_of = [&](size_t pixel, double* stored) {
    float value = 0.f;
    std::memcpy(&value, &depths[pixel * 4], sizeof(value));
    *stored = std::abs(double{value});
    // -2 or less: drawn, without a motion of its own (dxbc.hpp STANDING_WORD).
    return ((value == 0.f || value <= -2.f) ? size_t{0} : (value < 0.f ? size_t{1} : size_t{2}));
  };
  for (const auto& draw : scene.draws) {
    const auto corners = scene.Corners(draw);
    for (size_t first = 0; first < corners.size(); first += 3) {
      const Man& man = *men.at({corners[first].place[0], corners[first].place[2]});
      const bool rests = man.known && man.move == std::array<float, 3>{} && eyes[0] == eyes[1];
      std::array<Double2, 3> at = {};
      std::array<std::array<double, 4>, 3> now = {};
      std::array<std::array<double, 4>, 3> before = {};
      double same_depth = 1.0 / DEPTH_STEPS;
      for (size_t corner = 0; corner < 3; ++corner) {
        const Corner& drawn = corners[first + corner];
        const Double3 place = {drawn.place[0], drawn.place[1], drawn.place[2]};
        const Double3 world = CornerAt(drawn, place, eyes[1]);
        now[corner] = sea::Clip(camera_now, world);
        same_depth = std::max(same_depth, depth_error(world, now[corner]));
        before[corner] = sea::Clip(camera_before, (man.known ? CornerAt(drawn, {place[0] + man.move[0], place[1] + man.move[1], place[2] + man.move[2]}, eyes[0]) : world));
        at[corner] = sea::Pixel(camera_now, world);
        at[corner][0] += middle[0];
        at[corner][1] += middle[1];
      }
      const auto cross = [](const Double2& a, const Double2& b, const Double2& c) { return ((b[0] - a[0]) * (c[1] - a[1])) - ((b[1] - a[1]) * (c[0] - a[0])); };
      const double area = cross(at[0], at[1], at[2]);
      if (area == 0.0) continue;
      const auto length = [&](size_t a, size_t b) { return std::hypot(at[a][0] - at[b][0], at[a][1] - at[b][1]); };
      const double outside = -OUTSIDE * std::max({length(0, 1), length(1, 2), length(2, 0)}) / std::abs(area);
      const auto span = [&](size_t axis, UINT size) {
        const auto [least, most] = std::minmax({at[0][axis], at[1][axis], at[2][axis]});
        return std::array<UINT, 2>{static_cast<UINT>(std::clamp(std::floor(least), 0.0, static_cast<double>(size))), static_cast<UINT>(std::clamp(std::ceil(most), 0.0, static_cast<double>(size)))};
      };
      const auto columns = span(0, WIDTH);
      const auto lines = span(1, HEIGHT);
      for (UINT y = lines[0]; y < lines[1]; ++y) {
        for (UINT x = columns[0]; x < columns[1]; ++x) {
          const size_t pixel = (size_t{y} * WIDTH) + x;
          if (depth_stencil[(pixel * 4) + 3] == 0) continue;
          const Double2 centre = {x + 0.5, y + 0.5};
          const Double3 parts = {cross(at[1], at[2], centre) / area, cross(at[2], at[0], centre) / area, cross(at[0], at[1], centre) / area};
          if (std::ranges::any_of(parts, [outside](double part) { return part < outside; })) continue;
          double depth = 0.0;
          std::array<double, 4> last = {};
          for (size_t corner = 0; corner < 3; ++corner) {
            depth += parts[corner] * now[corner][2] / now[corner][3];
            for (size_t element = 0; element < last.size(); ++element) last[element] += parts[corner] / now[corner][3] * before[corner][element];
          }
          if (std::abs(depth - drawn_depth(pixel)) > same_depth) continue;
          std::array<float, 2> motion = {};
          std::memcpy(motion.data(), &motions[pixel * 8], sizeof(motion));
          double stored = 0.0;
          const size_t word = word_of(pixel, &stored);
          const double off = (word == 0 ? 0.0
                                        : std::max(std::abs(motion[0] - ((last[0] / last[3] * 0.5 * WIDTH) - (centre[0] - middle[0]))),
                                                   std::abs(motion[1] - ((last[1] / last[3] * -0.5 * HEIGHT) - (centre[1] - middle[1])))));
          const bool good = word == (rests ? size_t{0} : (man.known ? size_t{2} : size_t{1})) && off <= MOTION_BAR
                            && (word == 0 || std::abs(stored - drawn_depth(pixel)) <= DEPTH_BAR);
          Fit& fit = fits[pixel];
          if (good > fit.good || (good == fit.good && off < fit.off)) fit = {.off = off, .good = good};
          fit.found = true;
        }
      }
    }
  }
  PixelVerdict verdict;
  for (size_t pixel = 0; pixel < fits.size(); ++pixel) {
    if (depth_stencil[(pixel * 4) + 3] == 0) continue;
    const Fit& fit = fits[pixel];
    if (!fit.found) {
      ++verdict.unfound;
      continue;
    }
    double stored = 0.0;
    ++verdict.judged;
    ++verdict.words[word_of(pixel, &stored)];
    verdict.worst = std::max(verdict.worst, fit.off);
    verdict.off += (fit.good ? 0u : 1u);
  }
  return verdict;
}

// Targets 0 to 2, depth and stencil of a scene, by the game or with our motion in its draws; `motion`: what ours left in targets 6 and 7.
static std::array<std::vector<uint8_t>, 4> Picture(Host* host, const Row& row, Rig* rig, const Scene& scene, const std::function<void(size_t)>& begin, bool ours, size_t* pixels, PixelVerdict* motion = nullptr) {
  rig->Install(host, row);
  std::array<Double3, 2> eyes = {};
  for (const bool shown : {false, true}) {
    om::ClearMotionTargets();
    begin(shown ? 1 : 0);
    std::ranges::copy(sea::view_eye, eyes[shown ? 1 : 0].begin());
    rig->Write(scene);
    if (shown && ours) HandTableOver(scene, 9);
    constexpr std::array<float, 4> CLEAR = {};
    for (const auto& view : color_views) context->ClearRenderTargetView(view.Get(), CLEAR.data());
    context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
    for (const auto& draw : scene.draws) {
      rig->Bind(*host, draw);
      const bool drawn = ours && Rig::AskMotion(*host, draw);
      Require(drawn == (shown && ours), "a pictured cards' draw");
      context->DrawIndexedInstanced(draw.index_count, 1, draw.first_index, 0, 0);
    }
    EndFrame();
  }
  std::array<std::vector<uint8_t>, 4> picture;
  for (size_t target = 0; target < colors.size(); ++target) picture[target] = ReadTexture(colors[target].Get(), 16);
  picture[3] = ReadTexture(depth_texture.Get(), 4);
  *pixels = 0;
  for (size_t at = 3; at < picture[3].size(); at += 4) *pixels += (picture[3][at] != 0 ? 1u : 0u);  // the stencil
  if (motion != nullptr) *motion = JudgePixels(scene, eyes, picture[3]);
  return picture;
}

static ComPtr<ID3D11ShaderResourceView> PictureView(const D3D11_TEXTURE2D_DESC& desc, const void* texels, UINT row_bytes) {
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = row_bytes};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())), "the cards' picture");
  return view;
}

// 100 cards before an eye at `eye`, `nearest` to `farthest` metres away, each where it was `frame` frames after the first.
static Scene MakeCards(const Double3& eye, double nearest, double farthest, int frame, bool one_new) {
  constexpr uint32_t CARDS = 100;
  constexpr uint32_t IN_THE_FIRST = 60;
  Scene scene;
  std::mt19937 random(2654);
  std::uniform_real_distribution<double> unit(0.0, 1.0);
  const UINT second_offset = (3 * sizeof(Corner)) + (IN_THE_FIRST * 4 * sizeof(Corner));
  scene.vertices.resize(3 * sizeof(Corner));  // the game's cards start behind others' too
  scene.indices.resize(12, 0xFFFF);
  std::vector<uint32_t> texels(size_t{256} * 256);
  std::ranges::generate(texels, [&random] { return random() | (random() % 4 != 0 ? 0xFF000000u : 0u); });
  constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = 256, .Height = 256, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0},
                                         .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const auto picture = PictureView(DESC, texels.data(), 256 * 4);
  constexpr std::array<float, 4> COLORIMETRY = {1.f, 2.2f, 1.f / 2.2f, 0.f};
  const auto colorimetry = MakeBuffer(sizeof(COLORIMETRY), D3D11_BIND_CONSTANT_BUFFER, COLORIMETRY.data());
  scene.draws = {{12, IN_THE_FIRST * CARD_INDICES, 3 * sizeof(Corner), picture, colorimetry},
                 {12 + (IN_THE_FIRST * CARD_INDICES), (CARDS - IN_THE_FIRST) * CARD_INDICES, second_offset, picture, colorimetry}};
  for (uint32_t card = 0; card < CARDS; ++card) {
    const double distance = nearest + ((farthest - nearest) * unit(random));
    const double across = distance * 1.6 * (unit(random) - 0.5);
    const double pace = (card % 3 == 0 ? 0.0 : 0.12 * unit(random));  // 7 m/s at 60 frames a second
    const double heading = 2.0 * std::numbers::pi * unit(random);
    const auto place_at = [&](int when) {
      return std::array<float, 3>{static_cast<float>(eye[0] + across + (pace * when * std::cos(heading))), static_cast<float>(eye[1] - 12.0 + (0.1 * pace * when)),
                                  static_cast<float>(eye[2] + distance + (pace * when * std::sin(heading)))};
    };
    const auto now = place_at(frame);
    const auto last = place_at(frame - 1);
    scene.men.push_back({.place = {now[0], now[2]}, .move = {last[0] - now[0], last[1] - now[1], last[2] - now[2]}, .known = !(one_new && card == 1)});
    const bool fallen = card % 4 == 1;
    const float mirrored = (card % 4 == 2 ? -1.f : 1.f);
    const auto half = [](float value) { return XMConvertFloatToHalf(value); };
    for (const uint32_t number : {0u, 1u, 2u, 3u}) {
      const float side = (number < 2 ? -1.f : 1.f);
      const float top = (number % 2 == 1 ? 1.f : 0.f);
      const Corner corner = {.place = {now[0], now[1] + (fallen ? 0.f : top * 1.9f), now[2]},
                             .turn = static_cast<float>(card % 8),
                             .frame = {half(0.375f), half(0.71875f), half(-0.9727f), half(fallen ? -1.f : 0.f)},
                             .size = {half(number < 2 ? 1.f : 0.f), half(1.f - top), half(side * mirrored * 0.6f), half(1.f)},
                             .fallen = {half(side * 0.6f), half(fallen ? side * mirrored * 0.4f : 0.f), half(fallen ? 0.3f - (top * 0.8f) : 0.f), half(fallen ? 0.1f : 0.f)},
                             .colour = {half(0.28f), half(0.0231f), half(0.0231f), 0},
                             .other = {half(0.5f), half(0.25f)},
                             .uv = {half(0.125f), half(0.0625f)}};
      const auto* const bytes = reinterpret_cast<const uint8_t*>(&corner);
      scene.vertices.insert(scene.vertices.end(), bytes, bytes + sizeof(corner));
    }
    const uint32_t first = (card < IN_THE_FIRST ? card : card - IN_THE_FIRST) * 4;
    for (const uint32_t corner : {0u, 2u, 3u, 0u, 3u, 1u}) scene.indices.push_back(static_cast<uint16_t>(first + corner));
  }
  return scene;
}

// The made scenes' camera of a frame: its rows with this frame's jitter, its eye and its view.
static void BeginMade(const Eye& eye, float step) {
  BeginFrame(Camera(eye), step);
  std::ranges::transform(eye.at, sea::view_eye.begin(), [](double value) { return static_cast<float>(value); });
  std::array<float, 36 * 4> constants = {};
  std::memcpy(constants.data(), camera_uploaded.data(), sizeof(constants));
  std::ranges::copy(sea::view_eye, constants.begin());
  std::ranges::copy(camera_now, constants.begin() + 4);  // the view's: a full one of its own
  context->UpdateSubresource(camera_constants.Get(), 0, nullptr, constants.data(), 0, 0);
}

static bool Good(const Verdict& verdict, size_t cards) {
  return verdict.corners == cards * CARD_INDICES && verdict.known == verdict.corners && verdict.judged >= verdict.corners / 2 && verdict.off == 0 && verdict.games != 0
         && verdict.trace == TraceLine(cards, cards, cards)
         && verdict.more.starts_with(std::format("{}{} asked for (0 left to the game); fallen {}, {} of them named;", MORE_LINE, cards, cards / 4, cards / 4))
         && verdict.left.starts_with(std::format("{}{} asked for ({} left to the game);", MORE_LINE, cards, cards));
}

static void Test() {
  const int failures_before = failures;
  Rig rig;
  camera_jitters = true;
  constexpr double TURN = std::numbers::pi / 180.0;
  struct Move {
    const char* name;
    Double3 step;
    double turn;
  };
  constexpr std::array<Move, 3> MOVES = {{{"the camera stands", {}, 0.0}, {"the camera moves 0.6 m a frame", {0.35, 0.05, 0.48}, 0.0}, {"the camera turns 1 degree a frame", {}, TURN}}};
  const auto run = [&](Host* host, const Row& row, const Double3& eye, const Move& move, const Arm& arm = {}, bool one_new = false) {
    const std::array<Scene, 2> scenes = {MakeCards(eye, 190.0, 900.0, 0, one_new), MakeCards(eye, 190.0, 900.0, 1, one_new)};
    return Judge(host, row, &rig, scenes, [&](size_t frame) {
      const auto back = static_cast<double>(frame) - 1.0;
      BeginMade({.at = {eye[0] + (back * move.step[0]), eye[1] + (back * move.step[1]), eye[2] + (back * move.step[2])}, .yaw = back * move.turn, .pitch = -0.05}, FRAME);
    }, arm);
  };
  for (const Row& row : ROWS) {
    const std::string name = "T-CARDS " + row.name;
    Host host = MakeCardHost(row);
    for (const double from_origin : {0.0, 300.0, 1000.0}) {
      const Double3 eye = {-0.8 * from_origin, 30.0, 0.6 * from_origin};
      for (const Move& move : MOVES) {
        const Verdict verdict = run(&host, row, eye, move);
        const bool still = move.step == Double3{};
        Check(Good(verdict, 100) && verdict.at_rest == (still ? 34 * CARD_INDICES : 0), std::format("{} {} m from the origin, {}", name, from_origin, move.name), verdict.Text());
      }
    }
    constexpr Double3 EYE = {-800.0, 30.0, 600.0};
    const Verdict new_man = run(&host, row, EYE, MOVES[1], {}, true);
    Check(new_man.known == 99 * CARD_INDICES && new_man.wrongly_known == 0 && new_man.off == 0 && new_man.trace == TraceLine(100, 100, 99), name + " a new man is not known", new_man.Text());
    const Verdict cut = run(&host, row, EYE, MOVES[1], {.cut = true});
    Check(cut.known == 0 && cut.off == 0, name + " a camera cut: nobody known", cut.Text());
    const Verdict none = run(&host, row, EYE, MOVES[1], {.table = false});
    Check(none.known == 0 && none.off == 0 && none.trace == TraceLine(100, 0, 0), name + " a frame without a table: nobody known", none.Text());
    const Verdict bit = run(&host, row, EYE, MOVES[1], {.one_bit_off = true});
    Check(bit.known == 99 * CARD_INDICES && bit.off == 0 && bit.trace == TraceLine(100, 99, 99), name + " a place one bit off is not named", bit.Text());
    const Scene near_cards = MakeCards(EYE, 15.0, 120.0, 1, false);
    const auto begin = [&](size_t) { BeginMade({.at = EYE, .pitch = -0.1}, FRAME); };
    std::array<size_t, 2> pixels = {};
    size_t differ = 0;
    camera_jitters = false;
    const auto game = Picture(&host, row, &rig, near_cards, begin, false, &pixels[0]);
    PixelVerdict motion;
    const auto ours = Picture(&host, row, &rig, near_cards, begin, true, &pixels[1], &motion);
    camera_jitters = true;
    const bool same = SamePicture(game, ours, &differ);
    Check(same && pixels[0] > 10000 && pixels[0] == pixels[1], name + " targets, depth and stencil", std::format("{} values differ, {} pixels drawn", differ, pixels[0]));
    Check(motion.Good(), name + " the motion's own targets, pixel by pixel", motion.Text());
  }
  if (control_header.empty()) {
    Host turned = MakeCardHost(ROWS[0], {{"CardCorner(v0.xyz + move.xyz, last_camera_position", "CardCorner(v0.xyz - move.xyz, last_camera_position"}});
    const Verdict verdict = run(&turned, ROWS[0], {-800.0, 30.0, 600.0}, MOVES[1]);
    Check(!Good(verdict, 100), "CONTROL T-CARDS the movement's sign turned must fail", verdict.Text());
  } else {
    const bool caught = failures != failures_before;
    failures = failures_before;
    Check(caught, "CONTROL T-CARDS " + control_header + " must fail");
  }
  camera_jitters = false;
}

// The recorded cards (see above).
static Scene ReadTake(const std::filesystem::path& folder) {
  std::ifstream file(folder / "manifest.json");
  Require(file.good(), "the take's manifest.json");
  const auto manifest = nlohmann::json::parse(file);
  const auto blob = [&](size_t copy) {
    auto bytes = Load((folder / "blobs" / manifest["copies"][copy]["subresources"][0]["blob"].get<std::string>()).string());
    Require(!bytes.empty(), "a blob");
    return bytes;
  };
  Scene scene;
  size_t vertices = 0;
  size_t indices = 0;
  for (const auto& event : manifest["events"]) {
    if (!event.contains("values") || !event["values"].contains("vs")) continue;
    const auto shader = event["values"]["vs"].get<std::string>();
    if (std::ranges::none_of(ROWS, [&](const Row& row) { return shader == std::format("0x{:08X}", row.hash); })) continue;
    const auto& host = event["host"];
    const auto& vertex_buffer = host["ia"]["vb"][0];
    const auto& index_buffer = host["ia"]["ib"];
    Require(vertex_buffer[2] == sizeof(Corner) && index_buffer[1] == static_cast<int>(DXGI_FORMAT_R16_UINT) && index_buffer[2] == 0 && host["draw"]["vertex_offset"] == 0, "the cards' buffers");
    if (scene.draws.empty()) {
      vertices = vertex_buffer[1].get<size_t>();
      indices = index_buffer[0].get<size_t>();
      scene.vertices = blob(vertices);
      const auto index_bytes = blob(indices);
      scene.indices.resize(index_bytes.size() / 2);
      std::memcpy(scene.indices.data(), index_bytes.data(), scene.indices.size() * 2);
      const auto camera = blob(host["vs"]["cb"][0][1].get<size_t>());
      Require(camera.size() == sizeof(scene.camera), "the camera's constants");
      std::memcpy(scene.camera.data(), camera.data(), camera.size());
    }
    const auto same = [&](size_t a, size_t b) { return manifest["copies"][a]["subresources"] == manifest["copies"][b]["subresources"]; };
    Require(same(vertices, vertex_buffer[1].get<size_t>()) && same(indices, index_buffer[0].get<size_t>()), "one buffer of cards");
    const auto& picture = host["ps"]["srv"][0];
    const auto& desc = manifest["copies"][picture[1].get<size_t>()]["desc"];
    const auto& texels = manifest["copies"][picture[1].get<size_t>()]["subresources"][0];
    const D3D11_TEXTURE2D_DESC texture = {.Width = desc["Width"], .Height = desc["Height"], .MipLevels = 1, .ArraySize = 1, .Format = static_cast<DXGI_FORMAT>(picture[2][0].get<int>()),
                                          .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const auto colorimetry = blob(host["ps"]["cb"][1][1].get<size_t>());
    scene.draws.push_back({.first_index = host["draw"]["first_index"], .index_count = host["draw"]["index_count"], .vertex_offset = vertex_buffer[3],
                           .picture = PictureView(texture, blob(picture[1].get<size_t>()).data(), texels["row_bytes"]),
                           .colorimetry = MakeBuffer(static_cast<UINT>(colorimetry.size()), D3D11_BIND_CONSTANT_BUFFER, colorimetry.data())});
  }
  Require(!scene.draws.empty(), "cards in the take");
  return scene;
}

static void TestTake() {
  std::vector<std::filesystem::path> folders;
  for (const auto& entry : std::filesystem::directory_iterator(rope_folder)) folders.push_back(entry.path());
  std::ranges::sort(folders);
  Require(folders.size() >= 2, "cards_take needs the folder of a take of two frames");
  std::array<Scene, 2> scenes = {ReadTake(folders[0]), ReadTake(folders[1])};
  // Who is who: the nearest card of the frame before, within half a metre (30 m/s).
  std::array<std::vector<std::array<float, 3>>, 2> places;
  for (size_t frame = 0; frame < scenes.size(); ++frame) {
    for (const auto& draw : scenes[frame].draws) {
      const auto corners = scenes[frame].Corners(draw);
      for (size_t corner = 0; corner < corners.size(); corner += CARD_INDICES) places[frame].push_back(corners[corner].place);
    }
  }
  size_t moving = 0;
  for (size_t frame = 0; frame < scenes.size(); ++frame) {
    for (const auto& now : places[frame]) {
      const auto apart = [&](const std::array<float, 3>& last) { return std::hypot(last[0] - now[0], last[2] - now[2]); };
      const auto last = *std::ranges::min_element(places[0], {}, apart);
      const bool known = apart(last) < 0.5f;
      scenes[frame].men.push_back({.place = {now[0], now[2]}, .move = {last[0] - now[0], last[1] - now[1], last[2] - now[2]}, .known = known});
      moving += (frame == 1 && known && last != now ? 1u : 0u);
    }
  }
  const size_t cards = places[1].size();
  Rig rig;
  const auto begin = [&](size_t frame) { sea::BeginTaken(scenes[frame].camera, frame == 0); };
  for (const Row& row : ROWS) {
    const std::string name = "T-CARDS recorded, " + row.name;
    Host host = MakeCardHost(row);
    const Verdict verdict = Judge(&host, row, &rig, scenes, begin);
    const auto known = static_cast<size_t>(std::ranges::count(scenes[1].men, true, &Man::known));
    Check(known != 0 && verdict.known == known * CARD_INDICES && verdict.wrongly_known == 0 && verdict.judged != 0 && verdict.off == 0 && verdict.trace == TraceLine(cards, cards, known),
          name + std::format(": {} of {} cards move", moving, cards), verdict.Text());
    // Every output, by a corner: the game's shader's and ours.
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 8> OUTPUTS = {{{0, "SV_Position", 0, 0, 4, 0}, {0, "TEXCOORD", 0, 0, 3, 0}, {0, "TEXCOORD", 1, 0, 2, 0}, {0, "TEXCOORD", 2, 0, 4, 0},
                                                                    {0, "TEXCOORD", 4, 0, 3, 0}, {0, "TEXCOORD", 5, 0, 4, 0}, {0, "TEXCOORD", 6, 0, 4, 0}, {0, "TEXCOORD", 7, 0, 3, 0}}};
    constexpr UINT OUTPUT_BYTES = 27 * 4;
    std::array<std::vector<uint8_t>, 2> outputs;
    for (const bool ours : {false, true}) {
      const auto& code = (ours ? host.draw_code : host.game_code);
      ComPtr<ID3D11GeometryShader> out;
      ComPtr<ID3D11VertexShader> vertex_shader;
      Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), OUTPUTS.data(), static_cast<UINT>(OUTPUTS.size()), &OUTPUT_BYTES, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                     nullptr, out.GetAddressOf()))
                  && SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, vertex_shader.GetAddressOf())),
              "the cards' outputs");
      begin(1);
      rig.Write(scenes[1]);
      outputs[ours ? 1 : 0] = Rig::Stream(scenes[1], out.Get(), OUTPUT_BYTES, [&](const Scene::Draw& draw) {
        rig.Bind(host, draw);
        context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      });
    }
    size_t apart = 0;
    for (size_t at = 0; at < outputs[0].size(); at += 4) apart += (std::memcmp(&outputs[0][at], &outputs[1][at], 4) != 0 ? 1u : 0u);
    Check(!outputs[0].empty() && apart == 0, name + ": every output the game's bits", std::format("{} of {} values differ", apart, outputs[0].size() / 4));
    std::array<size_t, 2> pixels = {};
    size_t differ = 0;
    const auto game = Picture(&host, row, &rig, scenes[1], begin, false, &pixels[0]);
    PixelVerdict motion;
    const auto ours = Picture(&host, row, &rig, scenes[1], begin, true, &pixels[1], &motion);
    const bool same = SamePicture(game, ours, &differ);
    Check(same && pixels[0] != 0 && pixels[0] == pixels[1], name + ": targets, depth and stencil", std::format("{} values differ, {} pixels drawn", differ, pixels[0]));
    Check(motion.Good(), name + ": the motion's own targets, pixel by pixel", motion.Text());
  }
  // What the draws cost, the game's and ours in turn.
  Host host = MakeCardHost(ROWS[0]);
  rig.Install(&host, ROWS[0]);
  std::array<std::vector<double>, 2> times;
  // In turn two frames the game's and two ours, the second of each timed: a frame behind the game's knows no camera of the last one.
  for (int frame = 0; frame < 260; ++frame) {
    om::ClearMotionTargets();
    begin(1);
    rig.Write(scenes[1]);
    const bool ours = frame % 4 >= 2;
    if (ours) HandTableOver(scenes[1], static_cast<uint32_t>(frame + 7));
    ComPtr<ID3D11Query> disjoint;
    std::array<ComPtr<ID3D11Query>, 2> stamps;
    constexpr D3D11_QUERY_DESC DISJOINT = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
    constexpr D3D11_QUERY_DESC STAMP = {.Query = D3D11_QUERY_TIMESTAMP};
    Require(SUCCEEDED(device->CreateQuery(&DISJOINT, disjoint.GetAddressOf())) && SUCCEEDED(device->CreateQuery(&STAMP, stamps[0].GetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&STAMP, stamps[1].GetAddressOf())), "queries");
    context->Begin(disjoint.Get());
    context->End(stamps[0].Get());
    for (const auto& draw : scenes[1].draws) {
      rig.Bind(host, draw);
      // The first frame's makes the soldiers' passes, without which no table is taken.
      const bool drawn = (ours || frame == 0) && Rig::AskMotion(host, draw);
      Require(drawn == ours, "a timed cards' draw");
      context->DrawIndexedInstanced(draw.index_count, 1, draw.first_index, 0, 0);
    }
    context->End(stamps[1].Get());
    context->End(disjoint.Get());
    EndFrame();
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) == S_FALSE) {}
    std::array<UINT64, 2> read = {};
    for (size_t at = 0; at < stamps.size(); ++at) {
      while (context->GetData(stamps[at].Get(), &read[at], sizeof(read[at]), 0) == S_FALSE) {}
    }
    if (frame >= 16 && frame % 2 == 1 && !clock.Disjoint && clock.Frequency != 0) times[ours ? 1 : 0].push_back(1e3 * static_cast<double>(read[1] - read[0]) / static_cast<double>(clock.Frequency));
  }
  Check(!times[0].empty() && !times[1].empty(), "COST the cards' draws, a report (no bar)", [&] {
    for (auto& side : times) std::ranges::sort(side);
    return std::format("{} draws, {} cards: the game's median {:.4f} ms (min {:.4f}), with their motion {:.4f} ms (min {:.4f})", scenes[1].draws.size(), cards, times[0][times[0].size() / 2], times[0].front(),
                       times[1][times[1].size() / 2], times[1].front());
  }());
}

}  // namespace cards
