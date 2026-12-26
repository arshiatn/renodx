/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Faster Grass (src\games\twattila\grass_once.hpp, grass_picture.hpp): each blade drawn once with no face culled is the picture the game's
// doubled blades make.
//   grass_once.exe --lists             the index lists of made meshes (no card)
//   grass_once.exe --frame <folder>    a recorded "draws" frame (pass_dump.hpp) up to its last grass draw: each grass draw as the game made it,
//                                      and beside it, on pictures of their own, the add-on's hook's and the planted ones'
// Exit 0: every bar holds; 1: one fails; 2: arguments, files, the device.
// The bars, written before the first run:
//   G1  after the depth pass and the colour pass of all the frame's grass the depth and the three targets are the game's, bit for bit; so are the
//       targets of our motion, depth and drawn normal where the frame has them (5 to 7, in both passes: the recording's shaders write them; the
//       first grass draw of each pass was recorded before they were bound).
//       Where they are not (a blade's other side has its corners the other way round: the card's rounding): the game's own draws are made with each
//       triangle's corners the other way round, its other faces culled and one stencil rule for both, and ours may be no further off than that: at
//       most 1.25 times its texels, no more steps in any channel. (12-25, before the first run of both faces' one stencil: the triangles begun one
//       corner further on changed no texel in three frames, they are the same way round.)
//   G2  the game's colour draws over our depth, as a colour pass has it that stays the game's, give our colour, bit for bit, or as G1.
//   G3  every mesh has a list, of exactly half its indices.
//   G4  everything bound for the draw and its arguments are the game's again after it; nothing changes where a mesh has no list or was written into, in another
//       pixel shader's draw, or with the row off; and a mesh first drawn without its list stays so until the present.
//   Planted, each must change a hundred texels or more AND fail G1's own bar: back faces culled in both passes, in the colour pass alone, one
//   blade missing, the game's first index kept and the game's stencil of the back faces kept (the wiring). Judged where grass covers 100,000
//   texels or more; a frame without a texel of it fails.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#define RT_LIGHT_LIST 1
#define RENODX_TW_TRACED_GI_FORM

#define main replay_main
#include "test/tw_d3d11_replay/replay.cpp"
#undef main

#include <optional>
#include <utility>

#include "src/games/twattila/grass_once.hpp"

#include "test/tw_draw_arms.hpp"

#include "test/no_dialogs.hpp"

extern "C" {
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace grass_test {

namespace once = twattila::grass_once;
namespace scene = twattila::rt_scene;
using draw_arms::Apart;
using draw_arms::Bound;
using draw_arms::Check;
using draw_arms::Now;
using twattila::grass_picture::Mesh;
using Arguments = renodx::utils::command_action::DrawIndexedArguments;
using Command = renodx::utils::command_action::CommandContext<Arguments>;
using Indices = std::vector<uint32_t>;

constexpr size_t LEAST_TEXELS = 100;       // a planted fault's
constexpr size_t FULL_PICTURE = 100'000;   // the texels of grass from which a frame judges the planted faults
constexpr std::array<uint32_t, 2> VERTEX_SHADERS = {0xF3741248, 0x01FA9CDE};

static float row_on = 1.f;

// ------------------------------------------------------------------------------------------------------------------- lists

static int Lists() {
  // A vertex: its place, its second normal, its colour; 12 bytes, the second normal at 4.
  const auto once_of = [](const Indices& indices, const std::vector<std::array<uint32_t, 3>>& vertices, std::optional<uint32_t> second_normal, uint32_t lowest = 0) {
    return twattila::grass_picture::Once(indices, std::span(reinterpret_cast<const uint8_t*>(vertices.data()), vertices.size() * 12), lowest, 12, second_normal);
  };
  // 0 to 2 a blade's front, 3 to 5 its back with another second normal; 6 to 8 and 9 to 11 a second one's.
  const std::vector<std::array<uint32_t, 3>> vertices = {{1, 7, 1}, {2, 7, 1}, {3, 7, 1}, {1, 8, 1}, {2, 8, 1}, {3, 8, 1}, {4, 7, 1}, {5, 7, 1}, {6, 7, 1}, {4, 8, 1}, {5, 8, 1}, {6, 8, 1}};
  auto swaying = vertices;
  swaying[4][2] = 2;  // the first back's second corner sways another way
  struct Case {
    const char* name;
    Indices indices;
    Indices wanted;
  };
  const std::vector<Case> cases = {
      {"a front and its back", {0, 1, 2, 5, 4, 3}, {0, 1, 2}},
      {"the back first", {5, 4, 3, 0, 1, 2}, {5, 4, 3}},
      {"the corners begun elsewhere", {0, 1, 2, 4, 3, 5}, {0, 1, 2}},
      {"two blades, the game's order", {6, 7, 8, 5, 4, 3, 11, 10, 9, 0, 1, 2}, {6, 7, 8, 5, 4, 3}},
      {"a blade twice over itself", {0, 1, 2, 0, 1, 2, 5, 4, 3, 5, 4, 3}, {0, 1, 2, 0, 1, 2}},
      {"nothing drawn stays out", {0, 0, 2, 0, 1, 2, 5, 4, 3}, {0, 1, 2}},
      {"a blade with one side", {0, 1, 2, 5, 4, 3, 6, 7, 8}, {}},
      {"a side twice, the other once", {0, 1, 2, 0, 1, 2, 5, 4, 3}, {}},
      {"both the same way round", {0, 1, 2, 3, 4, 5}, {}},
      {"no triangle", {0, 0, 0}, {}},
      {"no index", {}, {}},
  };
  for (const auto& each : cases) Check(once_of(each.indices, vertices, 4) == each.wanted, std::string("G3 lists: ") + each.name);
  Check(once_of(cases[0].indices, vertices, std::nullopt).empty(), "G3 lists: sides with other bytes and no second normal known: the game's");
  Check(once_of(cases[0].indices, swaying, 4).empty(), "G3 lists: sides that sway apart: the game's");
  const std::vector<std::array<uint32_t, 3>> from_third(vertices.begin() + 3, vertices.end());
  Check(once_of({6, 7, 8, 11, 10, 9}, from_third, 4, 3) == Indices{6, 7, 8}, "G3 lists: vertices read from the lowest on");
  // Each word of a mesh's name counts.
  const Mesh mesh = {.index_buffer = &vertices, .format = DXGI_FORMAT_R16_UINT, .index_offset = 2, .first_index = 3, .index_count = 6, .vertices = &cases, .stride = 28, .offset = 56, .base_vertex = 9};
  std::vector<Mesh> others(9, mesh);
  others[0].index_buffer = &swaying;
  others[1].format = DXGI_FORMAT_R32_UINT;
  others[2].index_offset = 4;
  others[3].first_index = 0;
  others[4].index_count = 9;
  others[5].vertices = &swaying;
  others[6].stride = 32;
  others[7].offset = 0;
  others[8].base_vertex = -9;
  Check(std::ranges::none_of(others, [&](const Mesh& other) { return other.Key() == mesh.Key(); }), "a mesh with any word another has another name");
  // The log says it once when no list comes: at the 600th picture with grass, those without grass not counted.
  const auto& said = once::internal::state.said[static_cast<size_t>(once::internal::Refusal::LIST)];
  bool early = false;
  for (uint32_t picture = 1; picture <= once::internal::PICTURES_WITHOUT_LIST; ++picture) {
    early = early || said;
    once::OnPresent();
    once::internal::state.picture[mesh.Key()] = {};
    once::OnPresent();
  }
  Check(!early && said, "the log: no list in 600 pictures with grass");
  return failures;
}

// ----------------------------------------------------------------------------------------------------------------- frames

static void DrawNow(const Arguments& arguments) {
  context->DrawIndexedInstanced(arguments.index_count, arguments.instance_count, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
}

struct HookDraw {
  bool changed = false;
  bool restored = false;
  uint32_t indices = 0;
};
// The grass draw bound now through the add-on's own hook, as command_action runs it: the hook, the draw with its arguments, the callback after it.
static HookDraw DrawHooked(draw_arms::GameList* list, uint32_t pixel_shader, const Arguments& game, bool left_out = false) {
  list->Bind(VERTEX_SHADERS[1], pixel_shader);
  Command command = {.cmd_list = list, .arguments = game, .matched_shader_hash = VERTEX_SHADERS[1]};
  const Bound before = Now();
  const auto result = once::OnGrassDraw(command);
  HookDraw drawn = {.changed = result.post_callback != nullptr && !(Now() == before), .indices = command.arguments.index_count};
  if (!left_out) {
    DrawNow(command.arguments);
    if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
  }
  if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
  drawn.restored = Now() == before && std::memcmp(&command.arguments, &game, sizeof(game)) == 0;
  return drawn;
}

// The grass draw bound now over another index list or with another rasterizer or depth-stencil state (null: as bound), put back after.
static void DrawOther(ID3D11Buffer* indices, ID3D11RasterizerState* rasterizer, ID3D11DepthStencilState* depth_state, const Arguments& arguments) {
  const Bound before = Now();
  if (indices != nullptr) context->IASetIndexBuffer(indices, DXGI_FORMAT_R32_UINT, 0);
  if (rasterizer != nullptr) context->RSSetState(rasterizer);
  if (depth_state != nullptr) context->OMSetDepthStencilState(depth_state, before.stencil_reference);
  DrawNow(arguments);
  context->IASetIndexBuffer(before.indices.Get(), before.index_format, before.index_offset);
  context->RSSetState(before.rasterizer.Get());
  context->OMSetDepthStencilState(before.depth_state.Get(), before.stencil_reference);
}

// A mesh's other lists, beside the one in the rays' runtime.
struct OtherLists {
  uint32_t count = 0;  // of the list with each blade once
  ComPtr<ID3D11Buffer> once;
  ComPtr<ID3D11Buffer> without_one;
  ComPtr<ID3D11Buffer> turned;  // the game's, each triangle's corners the other way round
};

enum Arm : size_t { OURS, TURNED, OVER_OURS, CULLED, COLOUR_CULLED, BLADE_MISSING, FIRST_KEPT, STENCIL_KEPT, ARMS };

// An arm's own depth and targets (JudgeFrame's live_targets), the game's as they were before the first grass draw into them.
struct Pictures {
  ComPtr<ID3D11Texture2D> depth;
  std::vector<ComPtr<ID3D11Texture2D>> targets;
};

static int JudgeFrame(const fs::path& folder) {
  Frame frame;
  const auto grass = [](const json& event) { return std::ranges::find(VERTEX_SHADERS, draw_arms::EventShader(event, "vs")) != VERTEX_SHADERS.end(); };
  if (!draw_arms::LoadUntil(folder, grass, &frame)) {
    std::printf("%s: no \"draws\" frame with a grass draw\n", folder.string().c_str());
    return 2;
  }
  scene::KeepGrassPictures();
  draw_arms::GameList list;
  std::array<Pictures, ARMS> arms;
  std::vector<ComPtr<ID3D11Texture2D>> live_targets;
  ComPtr<ID3D11Texture2D> live_depth;
  ComPtr<ID3D11Texture2D> without_grass;  // the depth before the first grass draw
  std::map<uint64_t, OtherLists> lists;
  std::map<ID3D11Buffer*, std::vector<uint8_t>> buffers;
  std::map<ID3D11RasterizerState*, ComPtr<ID3D11RasterizerState>> both_faces;
  std::map<ID3D11RasterizerState*, ComPtr<ID3D11RasterizerState>> other_faces;  // the front ones culled
  std::map<ID3D11DepthStencilState*, ComPtr<ID3D11DepthStencilState>> one_stencil;  // the back faces' test the front faces'
  size_t depth_draws = 0;
  size_t colour_draws = 0;
  size_t halved = 0;
  size_t right = 0;
  uint64_t game_indices = 0;
  uint64_t our_indices = 0;

  const auto bound_targets = [] {
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> views = {};
    context->OMGetRenderTargets(static_cast<UINT>(views.size()), views.data(), nullptr);
    std::vector<ComPtr<ID3D11Texture2D>> textures;
    for (auto* view : views) {
      ComPtr<ID3D11RenderTargetView> held;
      held.Attach(view);
      if (held) textures.push_back(draw_arms::TextureOf(held.Get()));
    }
    return textures;
  };
  // What the rays' worker makes of the mesh (tw_rt_state has the worker itself), and the planted lists.
  const auto make_lists = [&](const json& event, const Bound& bound, const Arguments& game, uint64_t key) {
    std::vector<reshade::api::input_element> told;
    std::vector<std::string> semantics;
    const auto& elements = event["host"]["ia"]["layout"];
    for (const auto& element : elements) semantics.push_back(element["semantic"]);
    for (size_t index = 0; index < elements.size(); ++index) {
      const auto& element = elements[index];
      told.push_back({.semantic = semantics[index].c_str(), .semantic_index = element["index"], .format = static_cast<reshade::api::format>(element["format"].get<uint32_t>()),
                      .buffer_binding = element["slot"], .offset = element["offset"], .instance_step_rate = element["step_rate"]});
    }
    const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = static_cast<uint32_t>(told.size()), .data = told.data()};
    const auto handle = reinterpret_cast<uint64_t>(bound.layout.Get());
    scene::internal::OnInitGrassLayout(list.get_device(), {}, 1, &subobject, {handle});
    const auto layout = scene::internal::grass_layouts.known.find(handle);
    if (layout == scene::internal::grass_layouts.known.end() || !layout->second.second_normal.has_value()) throw std::runtime_error("the grass's layout has no second normal");
    for (auto* buffer : {bound.indices.Get(), bound.vertices[0].Get()}) {
      if (!buffers.contains(buffer)) buffers[buffer] = draw_arms::ReadBuffer(buffer);
    }
    const bool wide = bound.index_format == DXGI_FORMAT_R32_UINT;
    Indices indices(game.index_count);
    for (size_t index = 0; index < indices.size(); ++index) {
      std::memcpy(&indices[index], &buffers[bound.indices.Get()].at(bound.index_offset + ((game.first_index + index) * (wide ? 4 : 2))), (wide ? 4 : 2));
    }
    const auto [lowest, highest] = std::ranges::minmax(indices);
    const auto& vertices = buffers[bound.vertices[0].Get()];
    const size_t first = bound.offsets[0] + (static_cast<size_t>(int64_t{game.vertex_offset} + lowest) * bound.strides[0]);
    const auto picture = twattila::grass_picture::Once(indices, std::span(vertices).subspan(first, size_t{highest - lowest + 1} * bound.strides[0]), lowest, bound.strides[0],
                                                       layout->second.second_normal);
    OtherLists made = {.count = static_cast<uint32_t>(picture.size())};
    Indices turned = indices;
    for (size_t index = 0; index < turned.size(); ++index) turned[index] = indices[(index - (index % 3)) + ((3 - (index % 3)) % 3)];
    made.turned = draw_arms::MakeBuffer(turned.data(), turned.size() * 4, D3D11_BIND_INDEX_BUFFER);
    if (picture.size() > 3) {
      made.once = draw_arms::MakeBuffer(picture.data(), picture.size() * 4, D3D11_BIND_INDEX_BUFFER);
      made.without_one = draw_arms::MakeBuffer(picture.data() + 3, (picture.size() - 3) * 4, D3D11_BIND_INDEX_BUFFER);
      const std::unique_lock lock(scene::internal::runtime.mutex);
      auto& mesh = scene::internal::runtime.cluster_meshes[~key];  // a set's own key is another (its mask is in it)
      mesh.picture = made.once;
      mesh.picture_count = made.count;
      mesh.mesh_key = key;
      scene::internal::runtime.picture_sets[key] = ~key;
    }
    halved += (picture.size() * 2 == indices.size() ? 1 : 0);
    return made;
  };

  const draws::Outcome outcome = draws::Replay(
      &frame,
      {.before =
           [&](const json& event, draws::Outcome*) {
             if (!grass(event)) return;
             if (!live_depth) {
               live_depth = draw_arms::TextureOf(Now().depth.Get());
               if (!live_depth) throw std::runtime_error("a grass draw without a depth");
               without_grass = draw_arms::Kept(live_depth.Get());
               for (auto& arm : arms) arm.depth = draw_arms::Kept(live_depth.Get());
             }
             for (const auto& target : bound_targets()) {
               if (std::ranges::find(live_targets, target) != live_targets.end()) continue;
               live_targets.push_back(target);
               for (auto& arm : arms) arm.targets.push_back(draw_arms::Kept(target.Get()));
             }
           },
       .after =
           [&](const json& event, draws::Outcome*) {
             if (!grass(event)) return;
             const Bound bound = Now();
             const auto targets = bound_targets();
             if (draw_arms::TextureOf(bound.depth.Get()) != live_depth) throw std::runtime_error("a grass draw over another depth than the first");
             std::vector<size_t> places;  // the draw's targets among live_targets
             for (const auto& target : targets) places.push_back(static_cast<size_t>(std::ranges::find(live_targets, target) - live_targets.begin()));
             const json& draw = event["host"]["draw"];
             const Arguments game = {.index_count = draw["index_count"], .instance_count = draw["instance_count"], .first_index = draw["first_index"],
                                     .vertex_offset = draw["vertex_offset"], .first_instance = draw["first_instance"]};
             const uint32_t pixel_shader = draw_arms::EventShader(event, "ps");
             const bool colour = pixel_shader != twattila::grass_fade::PREFILL_HASH;
             const auto theirs_depth = draw_arms::Kept(live_depth.Get());
             std::vector<ComPtr<ID3D11Texture2D>> theirs;
             for (const auto& target : targets) theirs.push_back(draw_arms::Kept(target.Get()));

             const uint64_t key = Mesh{.index_buffer = bound.indices.Get(), .format = bound.index_format, .index_offset = bound.index_offset, .first_index = game.first_index,
                                       .index_count = game.index_count, .vertices = bound.vertices[0].Get(), .stride = bound.strides[0], .offset = bound.offsets[0],
                                       .base_vertex = game.vertex_offset}
                                      .Key();
             if (!lists.contains(key)) {
               const bool first = lists.empty();
               const auto refused = [&](const char* what, uint32_t shader) {
                 const HookDraw drawn = DrawHooked(&list, shader, game, true);
                 Check(!drawn.changed && drawn.restored && drawn.indices == game.index_count, std::string("G4 ") + what);
               };
               if (first) refused("a mesh without a list: the game's draw", pixel_shader);
               lists[key] = make_lists(event, bound, game, key);
               if (first) {
                 refused("its list made after its first draw: the game's draw until the present", pixel_shader);
                 const auto written_in = [&](uint64_t written) {
                   const std::unique_lock lock(scene::internal::runtime.mutex);
                   scene::internal::runtime.cluster_meshes[~key].rewritten_frame = written;
                 };
                 once::OnPresent();
                 written_in(1);
                 refused("a mesh the game wrote into since its list was made", pixel_shader);
                 written_in(0);
                 once::OnPresent();
                 refused("another pixel shader", 0x12345678u);
                 row_on = 0.f;
                 refused("the row off", pixel_shader);
                 row_on = 1.f;
                 const HookDraw drawn = DrawHooked(&list, pixel_shader, game, true);
                 Check(drawn.changed && drawn.restored, "G4 a draw that a later hook leaves out: the game's state back at its end");
               }
             }
             const OtherLists& other = lists.at(key);
             auto& culls_none = both_faces[bound.rasterizer.Get()];
             auto& culls_front = other_faces[bound.rasterizer.Get()];
             if (!culls_none) {
               D3D11_RASTERIZER_DESC desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
               if (bound.rasterizer) bound.rasterizer->GetDesc(&desc);
               desc.CullMode = D3D11_CULL_NONE;
               device->CreateRasterizerState(&desc, culls_none.GetAddressOf());
               desc.CullMode = D3D11_CULL_FRONT;
               device->CreateRasterizerState(&desc, culls_front.GetAddressOf());
             }
             auto& both_tested = one_stencil[bound.depth_state.Get()];
             if (!both_tested && bound.depth_state) {
               D3D11_DEPTH_STENCIL_DESC desc = {};
               bound.depth_state->GetDesc(&desc);
               desc.BackFace = desc.FrontFace;
               device->CreateDepthStencilState(&desc, both_tested.GetAddressOf());
             }
             (colour ? colour_draws : depth_draws) += 1;
             game_indices += uint64_t{game.index_count} * game.instance_count;
             Arguments listed = game;
             listed.index_count = other.count;
             listed.first_index = 0;
             Arguments shorter = listed;
             shorter.index_count = std::max(other.count, 3u) - 3;
             Arguments kept_first = game;
             kept_first.index_count = other.count;
             for (size_t arm = 0; arm < arms.size(); ++arm) {
               context->CopyResource(live_depth.Get(), arms[arm].depth.Get());
               for (size_t index = 0; index < targets.size(); ++index) context->CopyResource(targets[index].Get(), arms[arm].targets[places[index]].Get());
               if (arm == OURS || (arm == OVER_OURS && !colour)) {
                 const HookDraw drawn = DrawHooked(&list, pixel_shader, game);
                 if (arm == OURS) {
                   right += (drawn.restored && (drawn.changed == (other.count != 0)) && (other.count == 0 || drawn.indices == other.count) ? 1 : 0);
                   our_indices += uint64_t{drawn.indices} * game.instance_count;
                 }
               } else if (arm == OVER_OURS || other.count == 0) {
                 DrawNow(game);
               } else if (arm == TURNED) {
                 Arguments from_first = game;
                 from_first.first_index = 0;
                 DrawOther(other.turned.Get(), culls_front.Get(), both_tested.Get(), from_first);
               } else if (arm == CULLED || (arm == COLOUR_CULLED && colour)) {
                 DrawOther(other.once.Get(), nullptr, nullptr, listed);
               } else if (arm == BLADE_MISSING) {
                 DrawOther(other.without_one.Get(), culls_none.Get(), both_tested.Get(), shorter);
               } else {
                 DrawOther(other.once.Get(), culls_none.Get(), (arm == STENCIL_KEPT ? nullptr : both_tested.Get()), (arm == FIRST_KEPT ? kept_first : listed));
               }
               context->CopyResource(arms[arm].depth.Get(), live_depth.Get());
               for (size_t index = 0; index < targets.size(); ++index) context->CopyResource(arms[arm].targets[places[index]].Get(), targets[index].Get());
             }
             context->CopyResource(live_depth.Get(), theirs_depth.Get());
             for (size_t index = 0; index < targets.size(); ++index) context->CopyResource(targets[index].Get(), theirs[index].Get());
           }});
  for (const auto& note : outcome.notes) std::printf("  %s\n", note.c_str());
  Check(outcome.refused == 0 && depth_draws != 0 && colour_draws != 0, "the frame's draws were made again",
        std::format("{} draws, {} not bound; {} grass depth draws, {} grass colour draws of {} meshes; {} of {} copies not as recorded", outcome.drawn, outcome.refused, depth_draws,
                    colour_draws, lists.size(), outcome.different, outcome.compared));
  Check(halved == lists.size(), "G3 every mesh has a list of exactly half its indices", std::format("{} of {}; {} indices drawn, the game {}", halved, lists.size(), our_indices, game_indices));
  Check(right == depth_draws + colour_draws, "G4 every draw: the game's state and arguments back", std::format("{} of {}", right, depth_draws + colour_draws));

  // The pictures after the last grass draw: the depth first, then the targets.
  const auto pictures_of = [](ID3D11Texture2D* depth, const std::vector<ComPtr<ID3D11Texture2D>>& targets) {
    std::vector<draw_arms::Picture> pictures = {draw_arms::ReadPicture(depth)};
    for (const auto& target : targets) pictures.push_back(draw_arms::ReadPicture(target.Get()));
    return pictures;
  };
  const auto theirs = pictures_of(live_depth.Get(), live_targets);
  const auto apart_of = [](const std::vector<draw_arms::Picture>& one, const std::vector<draw_arms::Picture>& other) {
    std::vector<Apart> apart;
    for (size_t index = 0; index < one.size(); ++index) apart.push_back(draw_arms::Compare(one[index], other[index]));
    return apart;
  };
  const auto said = [](const std::vector<Apart>& apart) {
    std::string text;
    for (const auto& [texels, steps] : apart) text += std::format("{}{} texels ({} steps)", (text.empty() ? "depth " : ", "), texels, steps);
    return text;
  };
  const auto ours = pictures_of(arms[OURS].depth.Get(), arms[OURS].targets);
  const auto turned = apart_of(theirs, pictures_of(arms[TURNED].depth.Get(), arms[TURNED].targets));
  std::printf("  the game's own draws with their triangles the other way round: %s\n", said(turned).c_str());
  const auto held = [&](const std::vector<Apart>& apart) {
    bool each = true;
    for (size_t index = 0; index < apart.size(); ++index) {
      each = each && apart[index].texels * 4 <= turned[index].texels * 5 && apart[index].steps <= turned[index].steps;
    }
    return each;
  };
  const auto judge = [&](const std::string& what, const std::vector<Apart>& apart) {
    const bool exact = std::ranges::all_of(apart, [](const Apart& each) { return each.texels == 0; });
    Check(held(apart), what + (exact ? ", bit for bit" : ", no further off than the game's draws with their triangles the other way round"), said(apart));
  };
  judge("G1 our depth and colour are the game's", apart_of(theirs, ours));
  judge("G2 the game's colour draws over our depth are ours", apart_of(ours, pictures_of(arms[OVER_OURS].depth.Get(), arms[OVER_OURS].targets)));
  const size_t covered = draw_arms::Compare(theirs[0], draw_arms::ReadPicture(without_grass.Get())).texels;
  Check(covered != 0, "grass stands in this picture", std::format("{} texels", covered));
  if (covered < FULL_PICTURE) {
    std::printf("NOT JUDGED the planted faults: too little grass here\n");
    return failures;
  }
  constexpr std::array<std::pair<Arm, const char*>, 5> PLANTED = {{{CULLED, "back faces culled in both passes"},
                                                                   {COLOUR_CULLED, "back faces culled in the colour pass alone"},
                                                                   {BLADE_MISSING, "one blade missing"},
                                                                   {FIRST_KEPT, "the game's first index kept"},
                                                                   {STENCIL_KEPT, "the game's stencil of the back faces kept"}}};
  for (const auto& [arm, name] : PLANTED) {
    const auto apart = apart_of(theirs, pictures_of(arms[arm].depth.Get(), arms[arm].targets));
    size_t texels = 0;
    for (const auto& each : apart) texels += each.texels;
    Check(texels >= LEAST_TEXELS && !held(apart), std::string("PLANTED ") + name + " must be found", said(apart));
  }
  return failures;
}

}  // namespace grass_test

int main(int argc, char** argv) try {
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  int code = 2;
  if (arguments.size() == 1 && arguments[0] == "--lists") {
    code = grass_test::Lists();
  } else if (arguments.size() == 2 && arguments[0] == "--frame") {
    if (!draw_arms::OpenDevice()) {
      std::printf("no D3D11 device\n");
      return 2;
    }
    twattila::grass_once::internal::row = &grass_test::row_on;
    twattila::grass_once::internal::pixel_shaders = twattila::grass_fade::HASHES;
    code = grass_test::JudgeFrame(arguments[1]);
    if (code == 2 && failures == 0) return 2;
  } else {
    std::printf("grass_once.exe --lists | --frame <folder>\n");
    return 2;
  }
  std::printf("TW GRASS ONCE %s: %s (%d failures, %.1f GB at most)\n", arguments[0].c_str(), (code == 0 ? "PASS" : "FAILED"), failures, tw_test::PrivateGb(true));
  return code == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAIL %s\n", error.what());
  return 1;
}
