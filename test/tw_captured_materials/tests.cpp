/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which corners and which materials go to the helper with a frame's captures and placements: the add-on's own Capture, Update and Trace
// (twattila/rt_core.hpp) and its table (rt_material_table.hpp) on the graphics card, a stand-in helper that takes every request, the row
// Hit Materials on. A mesh is known by the number each of its vertices carries; its capture's corner values are read back at the place the
// request names, so another mesh's corners show. A material is known by its texture and its sampler's address modes.
// order  a far tree's card, two new houses (the second one drawn twice, with two materials) and a unit in one frame: the cards go last
//        (RT_SUN_ONLY), each house keeps its own corners and material, card and unit have none, the second draw has its own material
//        and the house holds both. Faults: order (the two lists stay as they were drawn), corners_before (the second draw asks the record
//        of the frames before).
// bare   a new house whose pixel shader no one knows, alone in its frame: the request has no surface, so the helper takes no corners, and its
//        next draw, with a shader that is known, brings them beside its rows. CONTROL: another house in that frame needs none. Fault: no_request.
// again  a house whose buffer the game replaced, captured again and drawn a second time in that frame: its new record holds both materials
//        and none of its record of before. CONTROL: not captured once more in the next frame. Faults: not_held, untouched.
// stays  the same house for 1,000 frames more, with one of its two materials alone: the other's texture keeps its id, by the walk every
//        64th frame (rt_core.hpp KeepMasks). CONTROL: the id of the material that no record holds since `again` is nobody's. Fault: walk.
// grey   a house whose shader has no colour map: its material's word is 0xFFFF (a hit takes the colour it has without textures), not 0, which
//        a hit reads as black. CONTROL: 0 where the shader has one and the game binds nothing. Fault: black_floor.
// layouts  the game's input layouts as 32 recorded frames of its battles have them (RECORDED): their packed vectors are kept exactly, with any
//        of them in another format, or gone, they are not; a draw with such a layout takes its writer's form, or the floor's.
//        Faults: packed_name, packed_format, not_asked.
// lost   the textures of a house's material went, and the walk saw it: its next draw is captured again as the same mesh (without RT_NEW_MESH: a helper
//        without room for it keeps what stands). CONTROL: with its buffer gone it goes as a new one. Fault: another_mesh.
// waits  the same house, gone again while another mesh waits for room: it is placed as it stands, and its record holds the material it is drawn with.
//        Fault: waits_unheld.
// moving  two flags, two units, a cart of three instances out of a dynamic vertex buffer and one more unit in one frame: the flags and the cart
//        have a surface of their own, whose moving values are their own corners, the cart's instance after instance with its instances' words and
//        rows; a unit, another flag and a cart behind a flag do not join it, a unit behind a unit as large does. A frame with one flag alone brings materials.
//        A rope, five instances of a strip: a list's corners, instance after instance.
//        Ropes alike behind each other share a surface and a capture: the 4,032 of a battle at sea (tw_rope_fleet.hpp) have 136, and each keeps its
//        own corners, place and words. Behind two alike one has a surface of its own that differs in anything a surface or a capture says: its
//        length, texture, sampler, layout, whether its shader has instances' words, its mask's cut-off; so it has behind a placed draw or behind values that
//        are not the run's, and each whose shader has constants, and each cart (its rows stand behind its corners).
//        780 flags alike have one. Of 780 whose looks take turns 768 have a surface, the others and what comes behind them join as without the row,
//        things of one size alone; a run that began before the list was full still grows, and what can not go on with it has none.
//        A flag out of the main view takes no material. CONTROL: in it it does.
//        With a helper that takes compact draws a flag stays a capture; where the frame's vertices have no room for a
//        whole one it is a compact draw without a surface. CONTROL: a unit is a compact draw by then. Faults: joins, joins_surface, flag_compact,
//        flag_corners, cart_corners, cart_rows, flag_limit, flag_share, corners_unasked, material_unasked, layout_unasked, constants_unasked,
//        words_unasked, cut_unasked, rope_rows, list_asked, run_first, cart_alone, full_goes_on, things_limit, look_early, sizes_as_others.
// layers  the same draws once more for the see-through layers' own rays (see_through_capture.hpp): corners, values, instances' words and constants of a
//        leaf's draw and a grass one, the request, all bindings back, no room, a helper that opens, the buffers' end; not asked for: nothing.
//        NVIDIA room: none, it asks for the wiring of Attila's own draws. Faults: layer_place, layer_constants, layer_state, layer_mark, layer_opening, layer_always.
//        With the corners in the shared pieces (rt_pieces.hpp), as with every player of Attila 64: the layers have the draw, the main scene has it not.
//        Fault: layer_pieces.
// The materials come while the scene stands (R-2987), by the helper's word:
// joins  twelve houses, two trees (one stands upright, one along the ground) and a blend stand without them, then they come: no capture goes out,
//        each mesh gets its own corners' values once, beside its draw, and its material in that frame. Faults: a_triangle_off, wrong_rest.
// rests  those whose turn it is to rest are placed in that frame, a second draw of a house too, and rest again in the next. Fault: rests_on.
// twice  a house gets its values, its buffer goes, it is captured in the same frame: only the capture brings them. Fault: twice.
// lost   a request the helper does not take: the next one brings the values again. Fault: marked_early.
// whole  grass and a campaign plant, whose vectors an instance's rows turned, are captured whole once more, one in a frame without room for both;
//        they stand in their place while they wait. Fault: grass_added.
// share  3 M corners stand: three quarters of the list and 30 M triangles a second at the most go to them, each frame's new mesh comes in, none is
//        missing in any frame. Faults: no_quarter, no_budget.
// pause  behind a pause by the player, with another helper, and where the player asks for them first in the middle of a scene, it comes in anew; behind the
//        helper's own word it stays. CONTROL: with the materials on from its start nothing comes in twice. Faults: not_stale, always_stale, first_asked.
// own    the game's own capture versions with values, by two instances turned, scaled and moved otherwise: the words of the five layouts that get
//        them beside a draw are the same bits. CONTROL: grass's and the campaign plants' are not.
// holes  one draw with its colour map in each block format: only BC1, whose clear texels are black, has the record's flag MATERIAL_BLACK_HOLES.
//        CONTROL: a writer that cuts nothing has it with BC1 neither. Fault: any_format.
// second  a writer's second colour map (s_ambient_map) is the one that is bound when the draw's material is taken: the game's, another one that
//        stands in its place by then, the game's again; an empty slot is 0, which a hit reads as the game does. Fault: second_kept.
// full   more materials than the table has room for: the draws after them have record 0, whose colour map's word is 0xFFFF. Fault: black_record.
// sail   a sail among the soldiers' draws is known by its pixel shader: thin, each side its own triangles (RT_THIN, RT_THIN_TWICE), in the
//        scene by its G-buffer draw alone. CONTROL: the ships' tackle, the same vertex shader with another pixel shader, stays solid.
//        Faults: every_shader (the tackle is thin too), one_side (a ray through the sail pays its share twice).
// flags  Attila's flags: a rigid object's shader from a vertex buffer the processor writes. One whose picture the game alpha-tests is thin and keeps
//        that test with its own picture as its mask, one it does not is thin and whole; each side has its own triangles, the depth draw brings none.
//        CONTROL: the same shader from a fixed buffer is a house, solid. Faults: flag_whole (the cut-away part stays), fixed_too (every house is cloth).
// awning  a mesh drawn with a picture of cloth_table.hpp (its key given: tw_hit_textures has how the card works it out): solid until the key is there,
//        captured once more then, thin, one set of triangles, its row's mask and no alpha test, and never again in 200 frames; the next mesh with that
//        picture at its first capture; one the shadow pass drew first is the same mesh; one whose picture the game alpha-tests has the table's mask.
//        The carried flags' pictures, one a mask, give their mask by their key, and it parts cloth from pole: flag_row_missing, tdd_row_missing (a digit
//        of a key), flag_whole_picture, tdd_whole_picture (the pole is cloth).
//        CONTROL: the same shader with another picture stays solid. Faults: table_row (the picture's row is another's), whole_shader (all of that
//        shader is cloth), twice_set, foliage_set, cut_out_wins, asked_late (only a mesh that stands is asked), asked_for_ever, shader_in_key.
// refused  a house's second capture for which the helper had no room: its record says of its corners' values what it said before that capture.
//        Fault: refused_corners.
// let_go  the four buffers shared with the helper, the helper 16 requests behind: its word that it takes no materials, that word gone again soon, a
//        new scene's number (Shared::rt_device) under it, the row off. A request is done when the test opens the handles it named, as the helper
//        does, and writes its frame. Every one opens; the buffers go in the first present behind the last that named them, and come back under a
//        new number. CONTROL: once gone they open for nobody. Faults: go_at_once, go_early, go_at_device, go_by_answer, same_number.
// The leaves and grass that the game draws blended behind the light (Alpha Blend; SceneShader::blended_pixel_shaders), by the game's own pixel shaders:
// blended  a leaf and a grass mesh drawn so behind a frame's trace stand in the next frame's request, with their own corners and the material of
//        their G-buffer shader; the frame's values (snow) there are the next frame's own. CONTROLS: a blended shader that is not one of the 40, a leaf of
//        the G-buffer behind the trace: nothing. A frame without a trace takes them along to its end. Faults: early_return, target_rule, emptied,
//        any_blended, old_frame_values.
// crosses  a tree that goes from the G-buffer's draws to the blended ones and back stays one mesh with one material, and each frame's request places
//        it or tells it as drawn; of two trees of a mesh one crosses as the camera moves: the other's placement does not say that it is all of
//        them, also where a third one comes into view and the count stays, nor after a frame without a trace. CONTROLS: a house's does; two trees'
//        does where the camera stands, and one's alone too. Faults: two_meshes, two_materials, gone_once, whole, whole_by_count, whole_after_pause.
// late_rests  two trees of one mesh, a far and a near one, in every phase of the mesh's turns: the far one goes, the near one stays told in each frame. CONTROL:
//        both gone, it is not told. A leaf captured behind the trace waits for the answer to the next request. Fault: stamps.
// room   a swaying leaf drawn behind the trace takes its room of the next frame's, not of this one's, and its cluster set is the far leaf's: not sent
//        again. Fault: counts.
// loses  the hits' materials switched off (the helper's word) in the present behind a leaf drawn after the trace: the leaf goes, no request names its
//        corners, and drawn again with materials it comes in with them. Fault: late_kept.
// The corners go into the shared pieces (rt_pieces.hpp), as with every player of Attila 64; the stand-in helper says that it reads them:
// pieces  a house stands, the materials come: its corners' values are its own, written beside its draw, also in a frame with more corners than the shared
//        texture held, and the soldiers drawn around it keep their corners. No piece has room: nothing is told, the next frame brings them. Fault:
//        texture_room.
// pieces_late  a blended leaf behind the trace writes over nothing that a later request of the frame reads, and is in no request. Fault: late_in_pieces.
// recording  asked for by its name alone (RENODX_TW_RECORD is the process's): a blended leaf behind the trace is in no request of a recording, as in none
//        of the game's. CONTROL: a leaf of the G-buffer is. Fault: recorded_late.
// tests.exe <cell> <folder of the game's shaders, *.cso>: that cell's bars alone; all: every one. Exit 1: a bar failed. 3: the test's own setup.

// As addon.cpp.
#define TWATTILA_HIT_MATERIALS

#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_rope_fleet.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace bridge_api = twattila::dlaa_bridge;
namespace material = twattila::rt_material;
namespace action = renodx::utils::command_action;
namespace state = renodx::utils::state;
namespace pipeline = renodx::utils::pipeline;
using api_event = reshade::addon_event;

static std::array<std::vector<void*>, 512> event_lists;
static uint32_t no_room_lines = 0;
extern "C" __declspec(dllexport) const char* const NAME = "Captured materials test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  if (std::string_view(message).find("no room for more of what moves") != std::string_view::npos) {
    ++no_room_lines;
  }
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
}

namespace {

// 3: nothing is judged. 1: the asked cell has failed already, and its planted fault breaks a later one's setup too.
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit((!asked_cell.empty() && failures != 0) ? 1 : 3); } } while (false)

constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 32;
constexpr UINT MOST_CORNERS = 66;  // the longest rope's strip
constexpr uint32_t KNOWN_WRITER = 0x05EB66BA;    // a rigid one of the game's
constexpr uint32_t UNKNOWN_WRITER = 0x00000001;  // in no list
constexpr uint32_t FORM_WRITER = 0x00000002;     // the known one's map with a rigid object's form
constexpr uint32_t SAIL_WRITER = 0x00000005;
constexpr uint32_t NO_MAP_WRITER = 0x00000003;   // a blend of textures' form without a colour map, drawn with a rigid mesh: the floor
constexpr uint32_t CUT_WRITER = 0x00000006;      // the known one's map, and it cuts
constexpr uint32_t OWN_CONSTANTS_WRITER = 0x00000004;  // a rope's with a register of its own
constexpr uint32_t SECOND_WRITER = 0x00000007;   // the form one's with a second colour map at t5, s6 (8F8DCCC5's)
// The game's own capture versions with values, by numbers no shader has (cell `own`).
constexpr uint32_t OWN_RIGID = 0x57EA4F01;
constexpr uint32_t OWN_BLEND = 0x57EA4F02;
constexpr uint32_t OWN_BRANCH = 0x57EA4F03;
constexpr uint32_t OWN_LEAF = 0x57EA4F04;
constexpr uint32_t OWN_CAMPAIGN_TREE = 0x57EA4F05;
constexpr uint32_t OWN_GRASS = 0x57EA4F06;
constexpr uint32_t OWN_CAMPAIGN_VEGETATION = 0x57EA4F07;
constexpr uint32_t OWN_RIGID_MS = 0x57EA4F08;
constexpr uint32_t OWN_CUT_OUT = 0x57EA4F09;
constexpr uint32_t OWN_CUT_OUT_MS = 0x57EA4F0A;
constexpr uint32_t OWN_TERRAIN_BLEND = 0x57EA4F0B;
constexpr uint32_t OWN_WIND_BLEND = 0x57EA4F0C;
// The pixel shaders that a draw can have bound, by their place in `writers`: from SOLID_LEAF on with the game's own code.
constexpr size_t SOLID_LEAF = 6;
constexpr size_t BLENDED_LEAF = 7;
constexpr size_t SOLID_GRASS = 8;
constexpr size_t BLENDED_GRASS = 9;
constexpr size_t BLENDED_OTHER = 10;  // in no list
constexpr std::array<uint32_t, 11> WRITER_HASHES = {UNKNOWN_WRITER, KNOWN_WRITER, FORM_WRITER, NO_MAP_WRITER, OWN_CONSTANTS_WRITER, SAIL_WRITER,
                                                          0xC220BF1E, 0x1D1E0D36, 0x39F985CD, 0x0F7F49E2, 0x0000000B};
constexpr size_t PIXEL_STAGE = pipeline::GetShaderStageIndex(reshade::api::pipeline_stage::pixel_shader);

std::string_view asked_cell;
std::string_view cell;
int failures = 0;

void Bar(const char* what, bool good) {
  if (!asked_cell.empty() && asked_cell != cell) return;
  failures += good ? 0 : 1;
  std::printf("%s %s: %s\n", good ? "PASS" : "FAIL", std::string(cell).c_str(), what);
}

ComPtr<ID3DBlob> Compile(std::string_view source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "a shader does not compile");
    REQUIRE(code);
  }
  return code;
}

struct Look {
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11SamplerState> sampler;
  uint32_t address = 0;

  // As the table writes it.
  [[nodiscard]] uint32_t Word() const { return material::PackMaterialTexture(twattila::hit_textures::pages.Use(view.Get()), address, address, 0); }
};

struct Object {
  ComPtr<ID3D11Buffer> vertices;
  float number = 0.f;  // in each vertex's w
  UINT corners = 0;    // another count for each: how a capture is told from the others
  INT first_vertex = 0;
};

// The game's input layouts, a semantic's name, number and DXGI format each, out of 32 recorded frames of Attila's battles (the frame dumps' manifests of
// 2026-12-23: 347F3DD9 and E03E161C 36,402 draws, 77B993FD 1,377, 46C616F0 3,546). The blends' and the campaign trees' were never drawn there: the names
// their vertex shaders B06CB969 and 4657DA8A declare, with the rigid objects' formats [not recorded].
struct RecordedInput {
  const char* semantic = nullptr;
  uint32_t index = 0;
  uint32_t format = 0;
};
struct Recorded {
  const char* name = nullptr;
  material::Layout layout = {};
  std::vector<RecordedInput> inputs;
};
const std::vector<Recorded> RECORDED = {
    {"a rigid object's", material::Layout::RIGID, {{"POSITION", 0, 10}, {"TEXCOORD", 0, 10}, {"NORMAL", 0, 87}, {"NORMAL", 1, 87}, {"NORMAL", 2, 87}, {"COLOR", 0, 87}, {"POSITION", 1, 2},
                                                   {"POSITION", 2, 2}, {"POSITION", 3, 2}, {"POSITION", 4, 2}, {"POSITION", 5, 2}, {"POSITION", 6, 2}, {"POSITION", 7, 2}}},
    {"a branch's", material::Layout::BRANCH, {{"POSITION", 0, 10}, {"POSITION", 1, 10}, {"POSITION", 2, 10}, {"POSITION", 3, 10}, {"POSITION", 4, 10}, {"POSITION", 5, 34}, {"POSITION", 6, 10},
                                              {"POSITION", 7, 10}, {"TEXCOORD", 0, 2}, {"TEXCOORD", 1, 2}, {"TEXCOORD", 2, 2}, {"TEXCOORD", 3, 2}, {"TEXCOORD", 4, 2}, {"TEXCOORD", 5, 2}, {"TEXCOORD", 6, 6}}},
    {"a leaf's", material::Layout::LEAF, {{"POSITION", 0, 10}, {"POSITION", 1, 10}, {"POSITION", 2, 10}, {"POSITION", 3, 10}, {"POSITION", 4, 10}, {"POSITION", 5, 34}, {"POSITION", 6, 10},
                                          {"POSITION", 7, 10}, {"TEXCOORD", 0, 2}, {"TEXCOORD", 1, 2}, {"TEXCOORD", 2, 2}, {"TEXCOORD", 3, 2}, {"TEXCOORD", 4, 2}, {"TEXCOORD", 5, 2}, {"TEXCOORD", 6, 6}}},
    {"a blend's (not recorded)", material::Layout::BLEND, {{"POSITION", 0, 10}, {"TEXCOORD", 0, 10}, {"NORMAL", 0, 87}, {"NORMAL", 1, 87}, {"NORMAL", 2, 87}, {"COLOR", 0, 87}, {"POSITION", 1, 2},
                                                           {"POSITION", 2, 2}, {"POSITION", 3, 2}, {"TEXCOORD", 1, 2}}},
    {"a campaign tree's (not recorded)", material::Layout::CAMPAIGN_TREE, {{"POSITION", 0, 10}, {"TEXCOORD", 0, 10}, {"NORMAL", 0, 87}, {"NORMAL", 1, 87}, {"NORMAL", 2, 87}, {"COLOR", 0, 87},
                                                                           {"TEXCOORD", 1, 2}, {"POSITION", 1, 2}, {"POSITION", 2, 2}, {"POSITION", 3, 2}, {"POSITION", 4, 2}, {"POSITION", 5, 2}, {"POSITION", 6, 2}}},
};

}  // namespace

int main(int argc, char** arguments) {
  REQUIRE(argc > 2);
  asked_cell = (std::string_view(arguments[1]) != "all" ? arguments[1] : "");
  if (asked_cell == "recording") {
    REQUIRE(SetEnvironmentVariableW(L"RENODX_TW_RECORD", L"1") != FALSE);  // before RecorderAsked's first answer, which stays
  }
  const auto end = [] {
    std::printf("CAPTURED MATERIALS %s%s%s\n", std::string(asked_cell).c_str(), asked_cell.empty() ? "" : ": ", failures == 0 ? "PASS" : "FAIL");
    std::fflush(stdout);
    std::_Exit(failures == 0 ? 0 : 1);
  };
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  REQUIRE(adapter);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  static mock::Device device_proxy;
  device_proxy.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &device_proxy;
  cmd_list.native = context;

  const auto buffer_of = [&](UINT bind, std::span<const uint8_t> data, bool dynamic = false) {
    ComPtr<ID3D11Buffer> buffer;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(data.size()), .Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                    .CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0u};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, &buffer)));
    return buffer;
  };
  const auto bytes_of = [](const auto& values) { return std::span(reinterpret_cast<const uint8_t*>(values.data()), sizeof(values)); };
  const auto object_of = [&](float number, UINT corners, bool dynamic = false) {
    std::array<std::array<float, 4>, MOST_CORNERS> vertices = {};
    for (UINT corner = 0; corner < vertices.size(); ++corner) {
      vertices[corner] = {number * 100.f + static_cast<float>(corner % 3 == 1), static_cast<float>(corner % 3 == 2), static_cast<float>(corner / 3), number};
    }
    return Object{.vertices = buffer_of(D3D11_BIND_VERTEX_BUFFER, bytes_of(vertices), dynamic), .number = number, .corners = corners};
  };
  const auto look_of = [&](D3D11_TEXTURE_ADDRESS_MODE address, uint32_t colour) {
    Look look = {.address = static_cast<uint32_t>(address)};
    const std::vector<uint32_t> texels(size_t{64} * 64, colour);
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = 64 * 4};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = address, .AddressV = address, .AddressW = address, .MaxLOD = 100.f};
    ComPtr<ID3D11Texture2D> texture;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)));
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &look.view)));
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler, &look.sampler)));
    return look;
  };

  std::array<uint16_t, MOST_CORNERS> index_values = {};
  for (size_t index = 0; index < index_values.size(); ++index) index_values[index] = static_cast<uint16_t>(index);
  const auto indices = buffer_of(D3D11_BIND_INDEX_BUFFER, bytes_of(index_values));
  // A band's triangles as a list: each shares two vertices with the one before.
  std::array<uint16_t, MOST_CORNERS> band_values = {};
  for (size_t index = 0; index < band_values.size(); ++index) band_values[index] = static_cast<uint16_t>((index / 3) + (index % 3));
  const auto band_indices = buffer_of(D3D11_BIND_INDEX_BUFFER, bytes_of(band_values));
  const auto camera_buffer = buffer_of(D3D11_BIND_CONSTANT_BUFFER, bytes_of(std::array<float, 64>{}));  // the capture asks for one at Host::camera_slot
  const Object card = object_of(1.f, 6);
  const Object first_house = object_of(2.f, 36);
  const Object second_house = object_of(3.f, 24);
  const Object bare_house = object_of(4.f, 18);
  const Object unit = object_of(5.f, 12);
  const Object warm_up = object_of(6.f, 30);
  const Object grey_house = object_of(7.f, 9);
  const Object hollow_house = object_of(8.f, 15);
  const Object exact_house = object_of(9.f, 21);
  const Object inexact_house = object_of(10.f, 27);
  // A frame's captures of theirs: 33, 30 and 6 x 3 corners, the units' 12 + 12 and 21.
  const Object flag = object_of(11.f, 33);
  const Object other_flag = object_of(12.f, 30);
  const Object cart = object_of(13.f, 6, true);
  const Object joining_unit = object_of(14.f, 12);
  const Object last_unit = object_of(15.f, 21);
  const Object rope = object_of(16.f, 7);
  const Object other_cart = object_of(17.f, 6, true);
  const Object between_house = object_of(18.f, 39);
  // A battle's ropes, each a strip with its own number and place.
  std::vector<std::array<float, 4>> fleet_vertices(size_t{tw_test::FLEET_ROPES} * MOST_CORNERS);
  for (size_t vertex = 0; vertex < fleet_vertices.size(); ++vertex) {
    const auto number = static_cast<float>(100 + (vertex / MOST_CORNERS));
    const size_t corner = vertex % MOST_CORNERS;
    fleet_vertices[vertex] = {(number * 8.f) + static_cast<float>(corner % 3 == 1), static_cast<float>(corner % 3 == 2), static_cast<float>(corner / 3), number};
  }
  const auto fleet_buffer = buffer_of(D3D11_BIND_VERTEX_BUFFER, std::span(reinterpret_cast<const uint8_t*>(fleet_vertices.data()), fleet_vertices.size() * sizeof(fleet_vertices[0])));
  std::vector<Object> fleet;
  for (const auto& [corners, ropes] : tw_test::FLEET) {
    for (uint32_t index = 0; index < ropes; ++index) {
      const size_t number = fleet.size();
      fleet.push_back({.vertices = fleet_buffer, .number = static_cast<float>(100 + number), .corners = corners, .first_vertex = static_cast<INT>(number * MOST_CORNERS)});
    }
  }
  const Object sail = object_of(19.f, 33);
  const Object tackle = object_of(20.f, 3);
  const Object cut_flag = object_of(23.f, 33, true);
  const Object whole_flag = object_of(24.f, 30, true);
  const Object painted_house = object_of(25.f, 27);
  const Object awning = object_of(26.f, 27);
  const Object far_awning = object_of(27.f, 21);
  const Object shaded_awning = object_of(28.f, 15);
  const Object cut_awning = object_of(29.f, 18);
  const Object stall = object_of(30.f, 9);
  const Object refused_house = object_of(21.f, 36);
  const Object kept_house = object_of(22.f, 24);
  const Look wrapped = look_of(D3D11_TEXTURE_ADDRESS_WRAP, 0xFF102030u);
  const Look mirrored = look_of(D3D11_TEXTURE_ADDRESS_MIRROR, 0xFF405060u);
  const Look bordered = look_of(D3D11_TEXTURE_ADDRESS_BORDER, 0xFF708090u);
  const Look hollow = {.view = nullptr, .sampler = wrapped.sampler, .address = wrapped.address};

  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth;
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, &depth_texture)));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth_texture.Get(), nullptr, &depth)));
  ComPtr<ID3D11Texture2D> colour_texture;
  ComPtr<ID3D11RenderTargetView> colour;
  const D3D11_TEXTURE2D_DESC colour_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&colour_desc, nullptr, &colour_texture)));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(colour_texture.Get(), nullptr, &colour)));

  const auto game_code = Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }", "vs_5_0");
  const auto capture_code = Compile("void main(float4 p : POSITION, out float4 o : SV_Position, out float4 w : TEXCOORD0) { o = 0.f; w = float4(p.xyz, 1.f); }", "vs_5_0");
  const auto rows_code = Compile(
      "void main(float4 p : POSITION, out float4 o : SV_Position, out float4 r[4] : TEXCOORD0) {"
      " o = 0.f; r[0] = float4(1.f, 0.f, 0.f, 0.f); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = 0.f; }", "vs_5_0");
  const auto corner_values_code = Compile(
      "void main(float4 p : POSITION, uint v : SV_VertexID, uint n : SV_InstanceID, out float4 w : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
      " w = float4(p.xyz, 1.f); low = uint4(asuint(p.w), v, n, 9u); high = asuint(p); }", "vs_5_0");
  // A tree's still copies: along the ground, upright.
  const auto ground_values_code = Compile(
      "void main(float4 p : POSITION, uint v : SV_VertexID, uint n : SV_InstanceID, out float4 w : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
      " w = float4(p.xyz, 1.f); low = uint4(asuint(p.w), v, n, 10u); high = asuint(p); }", "vs_5_0");
  const auto upright_values_code = Compile(
      "void main(float4 p : POSITION, uint v : SV_VertexID, uint n : SV_InstanceID, out float4 w : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
      " w = float4(p.xyz, 1.f); low = uint4(asuint(p.w), v, n, 11u); high = asuint(p); }", "vs_5_0");
  // As rt_plant_facts_*: the mesh numbered 41 follows the ground, any other stands upright.
  const auto facts_code = Compile("void main(float4 p : POSITION, out float4 o : SV_Position, out float4 w : TEXCOORD0) { o = 0.f; w = float4(p.xyz, p.w == 41.f ? 0.f : 4095.f * 4096.f); }", "vs_5_0");
  const auto row_values_code = Compile(
      "void main(float4 p : POSITION, uint n : SV_InstanceID, out float4 r[4] : TEXCOORD0, out uint4 values[4] : RT_VALUES0) {"
      " r[0] = float4(1.f, 0.f, 0.f, 0.f); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = float4(p.w, n, 0.f, 0.f);"
      " for (uint i = 0u; i < 4u; ++i) values[i] = uint4(asuint(p.w), i, n, 0u); }", "vs_5_0");
  const auto code_of = [](const ComPtr<ID3DBlob>& blob) { return std::span(static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize()); };
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  const D3D11_INPUT_ELEMENT_DESC element = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  REQUIRE(SUCCEEDED(device->CreateVertexShader(game_code->GetBufferPointer(), game_code->GetBufferSize(), nullptr, &vertex_shader)));
  REQUIRE(SUCCEEDED(device->CreateInputLayout(&element, 1, game_code->GetBufferPointer(), game_code->GetBufferSize(), &layout)));
  ComPtr<ID3D11InputLayout> other_layout;
  REQUIRE(SUCCEEDED(device->CreateInputLayout(&element, 1, game_code->GetBufferPointer(), game_code->GetBufferSize(), &other_layout)) && other_layout != layout);
  ComPtr<ID3D11InputLayout> leaf_layout;
  REQUIRE(SUCCEEDED(device->CreateInputLayout(&element, 1, game_code->GetBufferPointer(), game_code->GetBufferSize(), &leaf_layout)) && leaf_layout != layout);

  // The stand-in helper: every request taken; what it was given is read from the shared block once Trace is back.
  auto& bridge = bridge_api::bridge;
  static bridge_api::Shared shared;
  static bridge_api::RtMaterialData material_data;
  ComPtr<ID3D11Device5> device5;
  REQUIRE(SUCCEEDED(device.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  bridge.shared = &shared;
  bridge.material_data = &material_data;
  shared.ready = 1;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  bridge.ray_tracing = true;
  // Where the corners go without the shared pieces, which this host does not ask for.
  const D3D11_TEXTURE2D_DESC corners_desc = {.Width = bridge_api::RT_TRANSFER_WIDTH, .Height = bridge_api::RT_TRANSFER_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                             .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&corners_desc, nullptr, &bridge.rt_vertices.texture))
          && SUCCEEDED(device->CreateUnorderedAccessView(bridge.rt_vertices.texture.Get(), nullptr, &bridge.rt_vertices.uav)));
  static std::atomic_uint32_t helper_takes = 1;  // 0: a request it answers and does not carry out
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0) {
      shared.evaluated = helper_takes;
      if (shared.rt_piece_test[0].number != 0) {
        shared.rt_piece_answer = (shared.rt_piece_test[0].number << bridge_api::RT_PIECE_ANSWER_SHIFT) | bridge_api::RT_PIECE_READS;
      }
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });
  helper.detach();  // the process ends with _Exit

  // The known writer: a rigid family's colour map at t0 with s0, and no constants: the table's part alone, not the decode's.
  const auto family = material::FamilyOf(KNOWN_WRITER);
  REQUIRE(family);
  {
    material::Map map = {.family = *family};
    map.textures.fill(material::NO_SLOT);
    map.samplers.fill(material::NO_SLOT);
    map.places.fill(material::NO_PLACE);
    map.textures[static_cast<size_t>(material::Role::DIFFUSE)] = 0;
    map.samplers[static_cast<size_t>(material::Role::DIFFUSE)] = 0;
    const std::unique_lock lock(material::internal::maps_mutex);
    material::internal::maps.insert_or_assign(KNOWN_WRITER, map);
    map.form = MATERIAL_KIND_FLOOR | MATERIAL_CUTS;
    material::internal::maps.insert_or_assign(CUT_WRITER, map);
    map.form = MATERIAL_KIND_RIGID;
    material::internal::maps.insert_or_assign(FORM_WRITER, map);
    material::Map second = map;
    second.form = MATERIAL_KIND_RIGID | MATERIAL_SECOND_COLOUR;
    second.textures[static_cast<size_t>(material::Role::DETAIL)] = 5;
    second.samplers[static_cast<size_t>(material::Role::DETAIL)] = 6;
    material::internal::maps.insert_or_assign(SECOND_WRITER, second);
    map.form = MATERIAL_KIND_BLEND;
    map.textures[static_cast<size_t>(material::Role::DIFFUSE)] = material::NO_SLOT;
    material::internal::maps.insert_or_assign(NO_MAP_WRITER, map);
    map.family = material::Family::ROPE;
    map.form = MATERIAL_KIND_ROPE;
    map.textures[static_cast<size_t>(material::Role::DIFFUSE)] = 0;
    map.ranges[0] = {.slot = 0, .first = 0, .count = 1};
    map.range_count = 1;
    map.registers = 1;
    material::internal::maps.insert_or_assign(OWN_CONSTANTS_WRITER, map);
  }

  constexpr uint32_t HOUSE_SHADER = 0x57EA4ED0;
  constexpr uint32_t FLAG_SHADER = 0x57EA4ED3;
  constexpr uint32_t ROPE_SHADER = 0x57EA4ED4;
  constexpr uint32_t BARE_ROPE_SHADER = 0x57EA4ED5;
  constexpr uint32_t NET_SHADER = 0x57EA4ED6;
  constexpr uint32_t TREE_SHADER = 0x57EA4ED8;
  constexpr uint32_t BLEND_SHADER = 0x57EA4ED9;
  constexpr uint32_t GRASS_SHADER = 0x57EA4EDA;
  constexpr uint32_t BUSH_SHADER = 0x57EA4EDB;
  constexpr uint32_t PAINTED_SHADER = 0x57EA4EDC;  // Attila's 347F3DD9: houses, and flags out of a written buffer
  constexpr uint32_t AWNING_SHADER = 0x57EA4EDD;   // the same as a camp's or a market's
  enum : size_t { FLAGS_AT = 3, ROPES_AT, BARE_ROPES_AT, NETS_AT, WIDE_NETS_AT, SAILS_AT, TREES_AT, BLENDS_AT, GRASS_AT, BUSHES_AT, PAINTED_AT, AWNINGS_AT, FAR_LEAF, NEAR_LEAF, FAR_GRASS, NEAR_GRASS, SHADER_COUNT };
  // The last four as addon.cpp's rows of leaves and grass, the far one's vertex shader first.
  static constexpr std::array<uint32_t, 1> SAILS = {SAIL_WRITER};
  const std::array<core::SceneShader, SHADER_COUNT> shaders = {{
      {.hash = HOUSE_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
      {.hash = 0x57EA4ED1, .capture_shader = code_of(capture_code), .dynamic = true, .sun_facing = true},
      {.hash = 0x57EA4ED2, .capture_shader = code_of(capture_code), .dynamic = true},
      {.hash = FLAG_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .every_draw = true},
      {.hash = ROPE_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .rope = true, .every_draw = true},
      {.hash = BARE_ROPE_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .every_draw = true},
      {.hash = NET_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .foliage = true, .alpha_cutoff = 0.25f, .every_draw = true},
      {.hash = NET_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .foliage = true, .alpha_cutoff = 0.75f, .every_draw = true},
      {.hash = 0x57EA4ED7, .capture_shader = code_of(capture_code), .dynamic = true, .thin_pixel_shaders = SAILS},
      {.hash = TREE_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .upright_rows_shader = code_of(rows_code),
       .rest_shaders = {code_of(capture_code), code_of(capture_code)}, .plant_facts_shader = code_of(facts_code), .sways = true},
      {.hash = BLEND_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
      {.hash = GRASS_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .foliage = true, .grass = true},
      {.hash = BUSH_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
      {.hash = PAINTED_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .cut_out_shader = code_of(capture_code), .thin_when_written = true},
      {.hash = AWNING_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .cut_out_shader = code_of(capture_code), .thin_when_written = true, .cloth_by_picture = true},
      {.hash = 0x57EA4EE0, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .foliage = true, .key_family = 0x57EA4EE0,
       .blended_pixel_shaders = twattila::blended_foliage::HASHES},
      {.hash = 0x57EA4EE1, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .foliage = true, .key_family = 0x57EA4EE0,
       .blended_pixel_shaders = twattila::blended_foliage::HASHES},
      {.hash = 0x57EA4EE2, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .foliage = true, .grass = true, .key_family = 0x57EA4EE2,
       .blended_pixel_shaders = twattila::blended_foliage::HASHES},
      {.hash = 0x57EA4EE3, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .foliage = true, .grass = true, .key_family = 0x57EA4EE2,
       .blended_pixel_shaders = twattila::blended_foliage::HASHES},
  }};
  const std::array<material::ValuesShaders, 27> values = {{
      {.hash = HOUSE_SHADER, .layout = material::Layout::RIGID, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = FLAG_SHADER, .layout = material::Layout::CLOTH, .capture = code_of(corner_values_code)},
      {.hash = ROPE_SHADER, .layout = material::Layout::ROPE, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = BARE_ROPE_SHADER, .layout = material::Layout::ROPE, .capture = code_of(corner_values_code)},
      {.hash = NET_SHADER, .layout = material::Layout::CLOTH, .capture = code_of(corner_values_code)},
      {.hash = TREE_SHADER, .layout = material::Layout::BRANCH, .rest = {code_of(ground_values_code), code_of(upright_values_code)}, .rows = code_of(row_values_code), .upright_rows = code_of(row_values_code)},
      {.hash = BLEND_SHADER, .layout = material::Layout::BLEND, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = GRASS_SHADER, .layout = material::Layout::GRASS, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = BUSH_SHADER, .layout = material::Layout::CAMPAIGN_VEGETATION, .capture = code_of(corner_values_code)},
      {.hash = PAINTED_SHADER, .layout = material::Layout::RIGID, .capture = code_of(corner_values_code), .cut_out = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = AWNING_SHADER, .layout = material::Layout::RIGID, .capture = code_of(corner_values_code), .cut_out = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = OWN_RIGID, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_sm3_values},
      {.hash = OWN_BLEND, .layout = material::Layout::BLEND, .capture = __rt_capture_rigid_blend_sm3_values},
      {.hash = OWN_BRANCH, .layout = material::Layout::BRANCH, .rest = {__rt_capture_branch_rest_ground_values, __rt_capture_branch_rest_upright_values}},
      {.hash = OWN_LEAF, .layout = material::Layout::LEAF, .rest = {__rt_capture_leaf_rest_ground_values, __rt_capture_leaf_rest_upright_values}},
      {.hash = OWN_CAMPAIGN_TREE, .layout = material::Layout::CAMPAIGN_TREE, .capture = __rt_capture_campaign_tree_values},
      {.hash = OWN_GRASS, .layout = material::Layout::GRASS, .capture = __rt_capture_grass_sm4_values},
      {.hash = OWN_CAMPAIGN_VEGETATION, .layout = material::Layout::CAMPAIGN_VEGETATION, .capture = __rt_capture_campaign_vegetation_values},
      {.hash = OWN_RIGID_MS, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_sm41_values},
      {.hash = OWN_CUT_OUT, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_cut_out_sm3_values},
      {.hash = OWN_CUT_OUT_MS, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_cut_out_sm41_values},
      {.hash = OWN_TERRAIN_BLEND, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_terrain_blend_sm3_values},
      {.hash = OWN_WIND_BLEND, .layout = material::Layout::BLEND, .capture = __rt_capture_rigid_blend_wind_sm3_values},
      {.hash = shaders[FAR_LEAF].hash, .layout = material::Layout::LEAF, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = shaders[NEAR_LEAF].hash, .layout = material::Layout::LEAF, .capture = code_of(corner_values_code), .rows = code_of(row_values_code), .drawn = code_of(corner_values_code)},
      {.hash = shaders[FAR_GRASS].hash, .layout = material::Layout::GRASS, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = shaders[NEAR_GRASS].hash, .layout = material::Layout::GRASS, .capture = code_of(corner_values_code), .rows = code_of(row_values_code), .drawn = code_of(corner_values_code)},
  }};
  material::surfaces.row = 1.f;
  material::surfaces.Install(values, __rt_surface_constants, true);
  core::InstallScene(shaders, {.camera = [](ID3D11Buffer*, core::Camera*) { return true; },
                               .render_size = [] { return std::array<UINT, 2>{WIDTH, HEIGHT}; }});
  auto& runtime = core::internal::runtime;

  // The bound pixel shader as ReShade's own list state has it.
  static state::internal::CommandListState<reshade::api::device_api::d3d11> bound;
  static std::array<pipeline::PipelineInfo, WRITER_HASHES.size()> writers;
  for (size_t writer = 0; writer < writers.size(); ++writer) {
    writers[writer].shader_details.push_back({.shader_hash = WRITER_HASHES[writer], .stage = reshade::api::pipeline_stage::pixel_shader});
  }
  ComPtr<ID3D11Buffer> weather;  // at each of a leaf's or grass draw's constant buffers

  const auto present = [] { core::Update({.sun_shadows = true, .reflections = true, .sprite_shadows = true}); };
  bool target = false;  // the draws are G-buffer draws, else depth draws
  bool pipeline_kept = true;  // what the game had bound at each draw stands behind its capture
  // One draw of `object` by shaders[`shader`], with `look` and writers[`writer`] or (null) the unknown writer: the captures it added.
  const auto draw = [&](const Object& object, size_t shader, const Look* look, size_t writer = 1, ID3D11InputLayout* bound_layout = nullptr, UINT instances = 1,
                        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, ID3D11Buffer* bound_indices = nullptr) {
    constexpr UINT STRIDE = 16;
    constexpr UINT OFFSET = 0;
    // Grass counts only where the game draws its colour, and what it blends has no colour target.
    const bool blended = writer == BLENDED_LEAF || writer == BLENDED_GRASS || writer == BLENDED_OTHER;
    context->OMSetRenderTargets(((target || shaders[shader].grass) && !blended) ? 1 : 0, colour.GetAddressOf(), depth.Get());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
    context->IASetInputLayout(bound_layout != nullptr ? bound_layout : layout.Get());
    context->IASetPrimitiveTopology(topology);
    context->IASetVertexBuffers(0, 1, object.vertices.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(bound_indices != nullptr ? bound_indices : indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    if (look != nullptr) {
      context->PSSetShaderResources(0, 1, look->view.GetAddressOf());
      std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers;
      samplers.fill(look->sampler.Get());
      context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    }
    if (writer >= SOLID_LEAF) {
      std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants;
      constants.fill(weather.Get());
      context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
    }
    bound.snapshot.bound_pipeline_infos[PIXEL_STAGE] = &writers[look != nullptr ? writer : 0];
    const auto captures = [&] {
      const std::unique_lock lock(runtime.mutex);
      return runtime.captures.size();
    };
    const size_t before = captures();
    action::CommandContext<action::DrawIndexedArguments> command = {
        .cmd_list = &cmd_list,
        .arguments = {.index_count = object.corners, .instance_count = instances, .first_index = 0, .vertex_offset = object.first_vertex, .first_instance = 0},
        .bound_state_cache = &bound.handle};
    const auto pipeline_now = [&] {
      std::array<ComPtr<IUnknown>, 13> now;
      D3D11_PRIMITIVE_TOPOLOGY now_topology = {};
      const auto keep = [](ComPtr<IUnknown>* kept, auto* object) { kept->Attach(object); };
      ID3D11VertexShader* vertex = nullptr;
      ID3D11GeometryShader* geometry = nullptr;
      ID3D11PixelShader* pixel = nullptr;
      ID3D11InputLayout* input = nullptr;
      ID3D11RasterizerState* raster = nullptr;
      ID3D11DepthStencilView* depth_view = nullptr;
      ID3D11RenderTargetView* target_view = nullptr;
      std::array<ID3D11Buffer*, 4> buffers = {};
      UINT stride = 0;
      UINT offset = 0;
      DXGI_FORMAT format = {};
      context->VSGetShader(&vertex, nullptr, nullptr);
      context->GSGetShader(&geometry, nullptr, nullptr);
      context->PSGetShader(&pixel, nullptr, nullptr);
      context->IAGetInputLayout(&input);
      context->RSGetState(&raster);
      context->OMGetRenderTargets(1, &target_view, &depth_view);
      context->SOGetTargets(1, &buffers[0]);
      context->VSGetConstantBuffers(0, 1, &buffers[1]);
      context->IAGetVertexBuffers(0, 1, &buffers[2], &stride, &offset);
      context->IAGetIndexBuffer(&buffers[3], &format, &offset);
      context->IAGetPrimitiveTopology(&now_topology);
      std::array<ID3D11Buffer*, 1> last = {};
      context->VSGetConstantBuffers(8, 1, last.data());
      keep(&now[0], vertex); keep(&now[1], geometry); keep(&now[2], pixel); keep(&now[3], input); keep(&now[4], raster); keep(&now[5], depth_view); keep(&now[6], target_view);
      for (size_t index = 0; index < buffers.size(); ++index) keep(&now[7 + index], buffers[index]);
      keep(&now[11], last[0]);
      return std::pair{now, now_topology};
    };
    const auto pipeline_before = pipeline_now();
    core::internal::Capture(command, shaders[shader]);
    pipeline_kept = pipeline_kept && pipeline_now() == pipeline_before;
    context->ClearState();
    return captures() - before;
  };
  core::Camera camera;  // it stands, but where a cell moves it
  const auto trace = [&] {
    runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
    core::Trace(context.Get(), nullptr, camera);
    const std::unique_lock lock(runtime.mutex);
    REQUIRE(runtime.traced_frame == runtime.frame);
  };

  // What the last request says.
  const auto capture_of = [&](const Object& object) {
    const auto end = shared.rt_captures + shared.rt_capture_count;
    return static_cast<uint32_t>(std::ranges::find(shared.rt_captures, end, object.corners, &bridge_api::RtCapture::vertex_count) - shared.rt_captures);
  };
  const auto material_of = [&](uint32_t word) {
    const uint32_t number = word & bridge_api::RT_SURFACE_NUMBER;
    return number != 0 && number <= shared.rt_surface_count ? material_data.surfaces[number - 1].material : UINT32_MAX;
  };
  const auto colour_map_of = [&](uint32_t word) {
    const uint32_t record = material_of(word);
    return record < shared.rt_material_count ? material_data.materials[record].textures[MATERIAL_MAP_DIFFUSE] : 0u;
  };
  // `count` rows of four words out of `buffer`, from its `first`th on.
  const auto read_back = [&](ID3D11Buffer* buffer, UINT first, UINT count) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)));
    const D3D11_BOX box = {first * 16, 0, 0, (first + count) * 16, 1, 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const std::span read(static_cast<const std::array<uint32_t, 4>*>(mapped.pData), count);
    std::vector<std::array<uint32_t, 4>> rows(read.begin(), read.end());
    context->Unmap(staging.Get(), 0);
    return rows;
  };
  // The corner values of `capture` from `first` on are `object`'s own, all of them, in their order, instance after instance.
  const auto values_own = [&](const Object& object, uint32_t capture, ID3D11Buffer* corner_values, uint32_t first, uint32_t instances) {
    const uint32_t corners = object.corners * instances;
    const auto rows = read_back(corner_values, first * 2, corners * 2);
    uint32_t own = 0;
    for (uint32_t corner = 0; corner < corners; ++corner) {
      const auto& low = rows[size_t{corner} * 2];
      own += (low[0] == std::bit_cast<uint32_t>(object.number) && low[1] == corner % object.corners && low[2] == corner / object.corners) ? 1u : 0u;
    }
    std::printf("  mesh %.0f: capture %u of %u, its values from corner %u on: %u of %u its own\n", object.number, capture, shared.rt_capture_count, first, own, corners);
    return own == corners;
  };
  // Those at the place the request names for `object`'s capture.
  const auto corners_own = [&](const Object& object) {
    const uint32_t capture = capture_of(object);
    if (capture == shared.rt_capture_count) return false;
    const uint32_t first = shared.rt_capture_values[capture];
    return first != bridge_api::RT_NO_CORNERS && values_own(object, capture, material::surfaces.VertexValues(), first, 1);
  };
  const auto placement_of = [&](uint64_t key) {
    const auto end = shared.rt_placements + shared.rt_placement_count;
    const auto found = std::ranges::find(shared.rt_placements, end, key, &bridge_api::RtPlacement::key);
    return found != end ? found : nullptr;
  };
  const auto held_of = [&](uint64_t key) {
    const std::unique_lock lock(runtime.mutex);
    const auto known = runtime.known.find(key);
    REQUIRE(known != runtime.known.end());
    return known->second.held;
  };

  // The device's objects are made at the first draw; the frames after it carry materials.
  present();
  REQUIRE(draw(warm_up, 0, &wrapped) == 1);
  trace();
  // The stand-in helper never answers the textures' lists: the wait for the cut-outs' masks runs out before the first cell
  // (hit_texture_pages.hpp MasksOnTheirWay; test/tw_rt_mesh_reuse M1 has its length).
  const auto masks_given_up = [&] {
    for (uint32_t list = 0; list < twattila::hit_textures::PROBE_LISTS; ++list) {
      present();
      core::Trace(context.Get(), nullptr, core::Camera{});
    }
    present();
  };
  masks_given_up();
  REQUIRE(material::surfaces.On());

  cell = "order";
  REQUIRE(draw(card, 1, nullptr) == 1);
  REQUIRE(draw(first_house, 0, &wrapped) == 1);
  REQUIRE(draw(second_house, 0, &mirrored) == 1);
  REQUIRE(draw(second_house, 0, &bordered) == 0);
  REQUIRE(draw(unit, 2, nullptr) == 1);
  trace();
  REQUIRE(shared.rt_capture_count == 4 && shared.rt_placement_count == 1);
  const uint64_t second_key = shared.rt_captures[capture_of(second_house)].key;
  Bar("the card, drawn first, goes last", capture_of(card) == 3 && (shared.rt_captures[3].flags & bridge_api::RT_SUN_ONLY) != 0u);
  Bar("the first house's corners are its own", corners_own(first_house));
  Bar("the second house's corners are its own", corners_own(second_house));
  Bar("the first house has its own material", colour_map_of(shared.rt_capture_surfaces[capture_of(first_house)]) == wrapped.Word());
  Bar("the second house has its own material", colour_map_of(shared.rt_capture_surfaces[capture_of(second_house)]) == mirrored.Word());
  for (const Object* other : {&card, &unit}) {
    Bar(other == &card ? "the card has none" : "the unit has none",
        shared.rt_capture_surfaces[capture_of(*other)] == 0u && shared.rt_capture_values[capture_of(*other)] == bridge_api::RT_NO_CORNERS);
  }
  Bar("the second house's second draw has its own material", shared.rt_placements[0].key == second_key && colour_map_of(shared.rt_placements[0].surface) == bordered.Word());
  const uint32_t mirrored_material = material_of(shared.rt_capture_surfaces[capture_of(second_house)]);
  const uint32_t bordered_material = material_of(shared.rt_placements[0].surface);
  const auto holds = [&](uint32_t record) {
    const auto held = held_of(second_key).materials;
    return std::ranges::find(held, record) != held.end();
  };
  Bar("the second house holds both", held_of(second_key).corners && held_of(second_key).materials.size() == 2 && holds(mirrored_material) && holds(bordered_material));
  const uint32_t mirrored_texture = mirrored.Word() & MATERIAL_TEXTURE_NUMBER;
  const uint32_t bordered_texture = bordered.Word() & MATERIAL_TEXTURE_NUMBER;

  cell = "bare";
  present();
  REQUIRE(draw(bare_house, 0, nullptr) == 1);
  trace();
  REQUIRE(shared.rt_capture_count == 1 && shared.rt_surface_count == 0);
  const uint64_t bare_key = shared.rt_captures[0].key;
  Bar("no surface in the request: no corners noted", !held_of(bare_key).corners);
  present();
  REQUIRE(draw(bare_house, 0, &wrapped) == 0);
  REQUIRE(draw(second_house, 0, &mirrored) == 0);
  trace();
  REQUIRE(placement_of(bare_key) != nullptr && placement_of(second_key) != nullptr);
  Bar("its next draw has its material and brings its values", colour_map_of(placement_of(bare_key)->surface) == wrapped.Word() && shared.rt_added_count == 1
                                                                 && shared.rt_added_corners[0].key == bare_key
                                                                 && values_own(bare_house, 0, material::surfaces.VertexValues(), shared.rt_added_corners[0].first_corner, 1));
  Bar("CONTROL: another house has its own already", colour_map_of(placement_of(second_key)->surface) == mirrored.Word());

  cell = "again";
  present();
  for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
    reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(second_house.vertices.Get())});
  }
  REQUIRE(draw(second_house, 0, &wrapped) == 1);
  REQUIRE(draw(second_house, 0, &bordered) == 0);
  trace();
  REQUIRE(shared.rt_capture_count == 1 && shared.rt_placement_count == 1);
  Bar("captured again: its corners are its own", corners_own(second_house));
  Bar("its second draw has its own material", colour_map_of(shared.rt_placements[0].surface) == bordered.Word());
  Bar("its new record holds both and none of before", held_of(second_key).corners && held_of(second_key).materials.size() == 2 && holds(bordered_material)
                                                          && holds(material_of(shared.rt_capture_surfaces[0])) && !holds(mirrored_material));
  present();
  Bar("CONTROL: not captured once more", draw(second_house, 0, &wrapped) == 0);
  trace();

  cell = "stays";
  auto& pages = twattila::hit_textures::pages;
  for (uint32_t frame = 0; frame < 1000; ++frame) {
    present();
    REQUIRE(draw(second_house, 0, &wrapped) == 0);
    trace();
  }
  Bar("the texture of its material that is not drawn any more is still there", pages.Keep(bordered_texture));
  Bar("CONTROL: the one that no record holds is not", !pages.Keep(mirrored_texture));

  cell = "grey";
  present();
  REQUIRE(draw(grey_house, 0, &wrapped, 3) == 1);
  REQUIRE(draw(hollow_house, 0, &hollow) == 1);
  trace();
  const auto record_of = [&](const Object& object) {
    const uint32_t record = material_of(shared.rt_capture_surfaces[capture_of(object)]);
    REQUIRE(record < shared.rt_material_count);
    return material_data.materials[record];
  };
  Bar("no colour map in the shader: the floor in a hit's colour without textures", record_of(grey_house).form == MATERIAL_KIND_FLOOR && record_of(grey_house).textures[MATERIAL_MAP_DIFFUSE] == 0xFFFFu);
  Bar("CONTROL: a colour map's slot that is empty: 0", record_of(hollow_house).textures[MATERIAL_MAP_DIFFUSE] == 0u);

  cell = "holes";
  {
    present();
    const std::unique_lock lock(runtime.mutex);
    const auto black_holes = [&](DXGI_FORMAT format, uint32_t writer) {
      const uint32_t block = (format == DXGI_FORMAT_BC1_UNORM || format == DXGI_FORMAT_BC1_UNORM_SRGB) ? 8 : 16;
      const std::vector<uint8_t> blocks(size_t{16} * 16 * block);
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = blocks.data(), .SysMemPitch = 16 * block};
      const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> view;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
      context->PSSetShaderResources(0, 1, view.GetAddressOf());
      context->PSSetSamplers(0, 1, wrapped.sampler.GetAddressOf());
      const auto taken = material::surfaces.Take(context.Get(), writer, material::Layout::RIGID);
      REQUIRE(taken.number != 0);
      return (material::surfaces.Request().materials[taken.material].form & MATERIAL_BLACK_HOLES) != 0;
    };
    for (const DXGI_FORMAT format : {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB}) Bar(std::format("a colour map of DXGI format {}, BC1: black where it is cut", static_cast<uint32_t>(format)).c_str(), black_holes(format, CUT_WRITER));
    for (const DXGI_FORMAT format : {DXGI_FORMAT_BC2_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, DXGI_FORMAT_BC7_UNORM}) {
      Bar(std::format("one of DXGI format {} has a colour of its own there", static_cast<uint32_t>(format)).c_str(), !black_holes(format, CUT_WRITER));
    }
    Bar("CONTROL: BC1 with a writer that cuts nothing: no flag", !black_holes(DXGI_FORMAT_BC1_UNORM, FORM_WRITER));
    context->ClearState();
  }

  cell = "layouts";
  // As the game makes an input layout at `made`.
  const auto make = [&](const std::vector<RecordedInput>& inputs, const void* made) {
    std::vector<reshade::api::input_element> elements;
    for (const auto& [semantic, index, format] : inputs) elements.push_back({.semantic = semantic, .semantic_index = index, .format = static_cast<reshade::api::format>(format)});
    const reshade::api::pipeline_subobject part = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = static_cast<uint32_t>(elements.size()), .data = elements.data()};
    pipeline::PipelineInfo info = {.pipeline = {reinterpret_cast<uintptr_t>(made)}, .device = &device_proxy};
    material::internal::OnInitPipeline(&info, 1, &part);
  };
  const auto exact = [&](const std::vector<RecordedInput>& inputs, material::Layout kind) {
    static const char place = 0;
    make(inputs, &place);
    return material::ExactInputs(&place, kind);
  };
  for (const auto& [name, kind, inputs] : RECORDED) {
    Bar(std::format("{} vectors are kept exactly", name).c_str(), exact(inputs, kind));
    uint32_t packed_inputs = 0;
    uint32_t caught = 0;
    for (const auto& packed : material::PACKED_INPUTS) {
      if (packed.layout != kind) continue;
      ++packed_inputs;
      auto changed = inputs;
      const auto input = std::ranges::find_if(changed, [&](const RecordedInput& candidate) { return packed.semantic == candidate.semantic && packed.index == candidate.index; });
      if (input == changed.end()) continue;
      input->format = DXGI_FORMAT_R32G32B32A32_FLOAT;
      const bool other_format = exact(changed, kind);
      changed.erase(input);
      caught += !other_format && !exact(changed, kind) ? 1u : 0u;
    }
    Bar(std::format("CONTROL: {} are not, with any of the {} in another format or gone", name, packed_inputs).c_str(), packed_inputs != 0 && caught == packed_inputs);
  }
  auto inexact = RECORDED[0].inputs;
  inexact[3].format = DXGI_FORMAT_R8G8B8A8_SNORM;  // NORMAL1
  make(RECORDED[0].inputs, layout.Get());
  make(inexact, other_layout.Get());
  present();
  REQUIRE(draw(exact_house, 0, &wrapped, 2) == 1);
  REQUIRE(draw(inexact_house, 0, &wrapped, 2, other_layout.Get()) == 1);
  trace();
  Bar("a draw with the game's layout has its writer's form", record_of(exact_house).form == MATERIAL_KIND_RIGID);
  Bar("CONTROL: with a normal in another format the floor's, and its colour map", record_of(inexact_house).form == MATERIAL_KIND_FLOOR && record_of(inexact_house).textures[MATERIAL_MAP_DIFFUSE] == wrapped.Word());

  cell = "second";
  {
    present();
    const std::unique_lock lock(runtime.mutex);
    const Look white = look_of(D3D11_TEXTURE_ADDRESS_WRAP, 0xFFFFFFFFu);
    context->IASetInputLayout(layout.Get());
    context->PSSetShaderResources(0, 1, wrapped.view.GetAddressOf());
    context->PSSetSamplers(0, 1, wrapped.sampler.GetAddressOf());
    const auto taken = [&](const Look& second) {
      context->PSSetShaderResources(5, 1, second.view.GetAddressOf());
      context->PSSetSamplers(6, 1, second.sampler.GetAddressOf());
      const auto draw_taken = material::surfaces.Take(context.Get(), SECOND_WRITER, material::Layout::RIGID);
      REQUIRE(draw_taken.number != 0);
      const auto& record = material::surfaces.Request().materials[draw_taken.material];
      REQUIRE(record.form == (MATERIAL_KIND_RIGID | MATERIAL_SECOND_COLOUR) && record.textures[MATERIAL_MAP_DIFFUSE] == wrapped.Word());
      return record.textures[MATERIAL_MAP_SECOND_COLOUR];
    };
    Bar("the game's own map", taken(mirrored) == mirrored.Word());
    Bar("another one bound in its place before the material is taken: that one", taken(white) == white.Word() && white.Word() != mirrored.Word());
    Bar("the game's own again", taken(mirrored) == mirrored.Word());
    Bar("an empty slot: 0", taken(hollow) == 0u);
    context->ClearState();
  }

  cell = "sail";
  present();
  REQUIRE(draw(sail, SAILS_AT, &wrapped, 5) == 0);  // its depth draw: thin things come in by their G-buffer draw
  target = true;
  REQUIRE(draw(sail, SAILS_AT, &wrapped, 5) == 1);
  REQUIRE(draw(card, 1, nullptr) == 1);  // between the two: under every_shader the tackle would join the sail's capture
  REQUIRE(draw(tackle, SAILS_AT, &wrapped, 0) == 1);
  target = false;
  trace();
  REQUIRE(shared.rt_capture_count == 3);
  constexpr uint32_t SHEET = bridge_api::RT_THIN | bridge_api::RT_THIN_TWICE;
  Bar("the sail is thin, each side its own triangles", (shared.rt_captures[capture_of(sail)].flags & SHEET) == SHEET);
  Bar("CONTROL: the tackle is solid", (shared.rt_captures[capture_of(tackle)].flags & SHEET) == 0u);

  cell = "flags";
  present();
  {
    // As OnCutOutShadowDraw does for a draw whose pixel shader cuts.
    ComPtr<ID3D11Resource> picture;
    wrapped.view->GetResource(&picture);
    const std::unique_lock lock(runtime.mutex);
    core::internal::NoteCutOutTexture(picture.Get());
  }
  REQUIRE(draw(cut_flag, PAINTED_AT, &wrapped) == 0 && draw(whole_flag, PAINTED_AT, &mirrored) == 0);
  target = true;
  REQUIRE(draw(cut_flag, PAINTED_AT, &wrapped) == 1 && draw(whole_flag, PAINTED_AT, &mirrored) == 1 && draw(painted_house, PAINTED_AT, &mirrored) == 1);
  target = false;
  trace();
  REQUIRE(shared.rt_capture_count == 3);
  {
    constexpr uint32_t CUT = bridge_api::RT_FOLIAGE | bridge_api::RT_SOLID_CUT_OUT;
    const auto flags_of = [&](const Object& object) { return shared.rt_captures[capture_of(object)].flags & (SHEET | CUT); };
    const auto mask_of = [&](const Object& object) { return shared.rt_capture_slices[capture_of(object)] & bridge_api::RT_MASK_ID; };
    Bar("a flag with holes: cloth, each side its own triangles, and its alpha test", flags_of(cut_flag) == (SHEET | CUT));
    Bar("its mask is its own picture", mask_of(cut_flag) == pages.Use(wrapped.view.Get()) && mask_of(cut_flag) != 0u);
    Bar("a flag without: cloth, whole", flags_of(whole_flag) == SHEET && mask_of(whole_flag) == 0u);
    Bar("CONTROL: the same shader from a fixed buffer: solid", flags_of(painted_house) == 0u);
  }

  cell = "awning";
  {
    constexpr uint32_t ANY = SHEET | bridge_api::RT_FOLIAGE | bridge_api::RT_SOLID_CUT_OUT;
    const auto flags_of = [&](const Object& object) { return shared.rt_captures[capture_of(object)].flags & ANY; };
    const auto key_of = [&](const Object& object) { return shared.rt_captures[capture_of(object)].key; };
    const auto row = std::ranges::find(twattila::cloth_table::ROWS, uint64_t{0x30F3506135A4D6D8}, &twattila::cloth_table::Row::key);  // market awnings, 128 x 256
    const twattila::cloth_table::Row picture = (row != twattila::cloth_table::ROWS.end())
        ? *row : twattila::cloth_table::Row{.key = 0x30F3506135A4D6D8, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = twattila::cloth_table::LINES};
    Look cloth = {.sampler = wrapped.sampler, .address = wrapped.address};
    ComPtr<ID3D11Texture2D> texture;
    const D3D11_TEXTURE2D_DESC desc = {.Width = picture.width, .Height = picture.height, .MipLevels = picture.mips, .ArraySize = 1, .Format = DXGI_FORMAT_BC1_UNORM_SRGB,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &cloth.view)));
    const auto mask_own = [&](const Object& object) {
      const auto& mask = runtime.objects.cloth_masks.at(picture.mask - 1);
      return mask != nullptr
             && (shared.rt_capture_slices[capture_of(object)] & bridge_api::RT_MASK_ID)
                    == pages.Use(mask.Get(), twattila::hit_textures::DEFINE_KEEP_TOP | twattila::hit_textures::DEFINE_ONE_CHANNEL);
    };

    present();
    target = true;
    REQUIRE(draw(awning, AWNINGS_AT, &cloth) == 1 && draw(stall, AWNINGS_AT, &mirrored) == 1);
    trace();
    REQUIRE(shared.rt_capture_count == 2);
    Bar("solid while its picture's key is on its way", flags_of(awning) == 0u);
    Bar("CONTROL: one with another picture is solid", flags_of(stall) == 0u);
    const uint64_t awning_key = key_of(awning);
    {
      auto& known = pages.textures_[pages.Use(cloth.view.Get())];
      REQUIRE(!known.content);
      known.content = {picture.key, known.define.view_format, known.define.size, known.define.mips};
    }
    present();
    const size_t again = draw(awning, AWNINGS_AT, &cloth);
    const size_t stall_again = draw(stall, AWNINGS_AT, &mirrored);
    trace();
    Bar("captured once more with it, the other one not", again == 1 && stall_again == 0);
    Bar("cloth, one set of triangles, no alpha test", again == 1 && flags_of(awning) == bridge_api::RT_THIN);
    Bar("over the one that stands", again == 1 && key_of(awning) == awning_key && (shared.rt_captures[capture_of(awning)].flags & bridge_api::RT_NEW_MESH) == 0u);
    Bar("its mask is its row's", again == 1 && mask_own(awning));
    size_t later = 0;
    for (uint32_t frame = 0; frame < 200; ++frame) {
      present();
      later += draw(awning, AWNINGS_AT, &cloth);
      later += draw(awning, AWNINGS_AT, &cloth);
      trace();
    }
    std::printf("  200 frames: captured %zu times\n", later);
    Bar("not captured again in 200 frames", later == 0);

    present();
    REQUIRE(draw(far_awning, AWNINGS_AT, &cloth) == 1);
    trace();
    Bar("another distance of it is cloth from its first capture on", flags_of(far_awning) == bridge_api::RT_THIN && mask_own(far_awning));

    present();
    target = false;
    REQUIRE(draw(shaded_awning, AWNINGS_AT, nullptr) == 1);
    target = true;
    trace();
    const uint64_t shaded_key = key_of(shaded_awning);
    Bar("one the shadow pass drew first: solid", flags_of(shaded_awning) == 0u);
    present();
    REQUIRE(draw(shaded_awning, AWNINGS_AT, &cloth) == 1);
    trace();
    Bar("cloth with its picture, the same mesh", flags_of(shaded_awning) == bridge_api::RT_THIN && key_of(shaded_awning) == shaded_key);

    present();
    {
      const std::unique_lock lock(runtime.mutex);
      core::internal::NoteCutOutTexture(texture.Get());
    }
    REQUIRE(draw(cut_awning, AWNINGS_AT, &cloth) == 1);
    trace();
    target = false;
    Bar("one whose picture the game alpha-tests: the table's mask, no alpha test", flags_of(cut_awning) == bridge_api::RT_THIN && mask_own(cut_awning));

    // The carried flags: key and mask are written here as numbers, the places by the models' own coordinates.
    struct Place {
      float u = 0.f;
      float v = 0.f;
    };
    struct Flag {
      const char* what = nullptr;
      uint64_t key = 0;
      uint32_t width = 0;
      uint32_t height = 0;
      DXGI_FORMAT family = DXGI_FORMAT_UNKNOWN;
      uint32_t mips = 0;
      uint32_t mask = 0;
      std::vector<Place> cloth;
      std::vector<Place> solid;
    };
    const std::array<Flag, 16> flags = {{
        {.what = "the standards with the Christ sign", .key = 0xF4D1063E1866D2A6, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 8, .cloth = {{0.42f, 0.2f}, {0.4f, 0.63f}}, .solid = {{0.1f, 0.5f}, {0.31f, 0.42f}}},
        {.what = "the pennant spear", .key = 0x5BD909A8189F7FCD, .width = 256, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 9, .cloth = {{0.7f, 0.7f}}, .solid = {{0.2f, 0.2f}}},
        {.what = "the quartered pennant spear", .key = 0xC3BB7FC45F70FC30, .width = 256, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 9, .cloth = {{0.7f, 0.7f}}, .solid = {{0.2f, 0.2f}}},
        {.what = "The Dawnless Days: Isengard's knotted banner", .key = 0xE2E883F04EEAAF33, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 5, .cloth = {{0.5f, 0.4f}}},
        {.what = "The Dawnless Days: Rohan's banner and its pole", .key = 0xE25CD986AD155266, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = 10, .cloth = {{0.5f, 0.4f}}, .solid = {{0.02f, 0.5f}}},
        {.what = "The Dawnless Days: the 9 m flags", .key = 0x74B154C261D3077C, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 11, .mask = 11, .cloth = {{0.7f, 0.5f}}, .solid = {{0.5f, 0.99f}}},
        {.what = "The Dawnless Days: Khazad-dum's banner", .key = 0x900518EAA4B98B84, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 12, .cloth = {{0.6f, 0.5f}}, .solid = {{0.9f, 0.1f}}},
        {.what = "The Dawnless Days: the Anduin vale", .key = 0x9379DB50E690FFAE, .width = 1024, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 13, .cloth = {{0.8f, 0.4f}}, .solid = {{0.5f, 0.92f}}},
        {.what = "The Dawnless Days: the raven", .key = 0x8CD8FDB43254AC26, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = 14, .cloth = {{0.75f, 0.4f}}, .solid = {{0.25f, 0.5f}}},
        {.what = "The Dawnless Days: the hanging flag of the Scots", .key = 0x31A6464730375AF1, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = 15, .cloth = {{0.7f, 0.5f}}, .solid = {{0.02f, 0.5f}}},
        {.what = "The Dawnless Days: the Welsh flag", .key = 0xC0CC36AE11740FBA, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = 16, .cloth = {{0.7f, 0.6f}}, .solid = {{0.6f, 0.92f}}},
        {.what = "The Dawnless Days: Erebor's banner", .key = 0x0EDBD08490EEA96E, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 17, .cloth = {{0.4f, 0.3f}}, .solid = {{0.1f, 0.5f}}},
        {.what = "The Dawnless Days: the Iron Hills", .key = 0x9A0567743CE7232A, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 18, .cloth = {{0.3f, 0.4f}}, .solid = {{0.9f, 0.5f}}},
        {.what = "The Dawnless Days: the orcs' knotted banner", .key = 0xD2F29E61835D2184, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = 19, .cloth = {{0.5f, 0.5f}}, .solid = {{0.97f, 0.5f}}},
        {.what = "The Dawnless Days: the Orocarni", .key = 0xF61B1AA54A496684, .width = 1024, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = 20, .cloth = {{0.1f, 0.6f}}, .solid = {{0.3f, 0.17f}}},
        {.what = "The Dawnless Days: the cloth under the camp's eagle", .key = 0xCB26EFC1B21165DF, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = 21, .cloth = {{0.67f, 0.65f}}, .solid = {{0.9f, 0.6f}}},
    }};
    for (const Flag& flag : flags) {
      const uint32_t mask = twattila::cloth_table::MaskOf(flag.key, flag.width, flag.height, flag.family, flag.mips);
      std::printf("  %s: mask %u\n", flag.what, mask);
      Bar("its picture has its row and its mask", mask == flag.mask);
      if (mask == twattila::cloth_table::NONE) continue;
      const auto blocks = twattila::cloth_table::BlocksOf(mask);
      const auto lets_light_through = [&](const Place& place) {
        const auto column = static_cast<uint32_t>(place.u * twattila::cloth_table::MASK_SIZE);
        const auto row = static_cast<uint32_t>(place.v * twattila::cloth_table::MASK_SIZE);
        const uint64_t block = blocks.at(((row / 4) * twattila::cloth_table::MASK_BLOCKS) + (column / 4));
        return ((block >> (16 + (3 * (((row % 4) * 4) + (column % 4))))) & 7u) == 0u;
      };
      Bar("its cloth lets light through", std::ranges::all_of(flag.cloth, lets_light_through));
      Bar("its pole and metal do not", std::ranges::none_of(flag.solid, lets_light_through));
    }
  }

  cell = "lost";
  present();
  pages.ReleaseAll();
  {
    const std::unique_lock lock(runtime.mutex);
    core::internal::KeepMasks();
  }
  REQUIRE(draw(second_house, 0, &wrapped) == 1);
  trace();
  Bar("captured again as the same mesh", (shared.rt_captures[capture_of(second_house)].flags & bridge_api::RT_NEW_MESH) == 0u);
  present();
  for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
    reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(second_house.vertices.Get())});
  }
  REQUIRE(draw(second_house, 0, &wrapped) == 1);
  trace();
  Bar("CONTROL: with its buffer gone as a new one", (shared.rt_captures[capture_of(second_house)].flags & bridge_api::RT_NEW_MESH) != 0u);

  cell = "waits";
  present();
  {
    const std::unique_lock lock(runtime.mutex);
    auto& house = runtime.known.at(second_key);
    house.gone = true;
    house.captured_again = false;
    house.reshaped = true;
    runtime.waiting[1] = {.first_frame = runtime.frame, .last_frame = runtime.frame, .triangles = 1};
  }
  REQUIRE(draw(second_house, 0, &bordered) == 0);
  trace();
  REQUIRE(placement_of(second_key) != nullptr);
  Bar("placed with its draw's material, which its record holds", colour_map_of(placement_of(second_key)->surface) == bordered.Word() && holds(material_of(placement_of(second_key)->surface)));

  cell = "moving";
  // The one capture with `object`'s corners `instances` times over has a surface of what moves, with `look`'s colour map, whose corners are its own.
  const auto moving_own = [&](const Object& object, const Look& look, uint32_t instances) {
    const auto end = shared.rt_captures + shared.rt_capture_count;
    const auto capture = static_cast<uint32_t>(std::ranges::find(shared.rt_captures, end, object.corners * instances, &bridge_api::RtCapture::vertex_count) - shared.rt_captures);
    if (capture == shared.rt_capture_count) return false;
    const uint32_t number = shared.rt_capture_surfaces[capture];
    if (number <= bridge_api::RT_SURFACES || number - bridge_api::RT_SURFACES > shared.rt_moving_surface_count) return false;
    const bridge_api::RtSurface& surface = material_data.surfaces[number - 1];
    return surface.instance_corners == object.corners && surface.material < shared.rt_material_count
           && material_data.materials[surface.material].textures[MATERIAL_MAP_DIFFUSE] == look.Word()
           && values_own(object, capture, material::surfaces.MovingValues(), surface.first_value, instances);
  };
  present();
  REQUIRE(draw(flag, 3, &wrapped) == 1);
  Bar("a unit behind a flag does not join it", draw(unit, 2, nullptr) == 1);
  Bar("CONTROL: a unit behind a unit as large does", draw(joining_unit, 2, nullptr) == 0);
  size_t own_captures = draw(other_flag, 3, &mirrored);
  own_captures += draw(cart, 0, &bordered, 1, nullptr, 3);
  Bar("nor does another flag, nor a cart", own_captures == 2);
  REQUIRE(draw(last_unit, 2, nullptr) == 1);
  trace();
  Bar("the first flag has its own surface, material and corners", moving_own(flag, wrapped, 1));
  Bar("so has the second", moving_own(other_flag, mirrored, 1));
  Bar("so has the cart, for its three instances", moving_own(cart, bordered, 3));
  const uint32_t unit_capture = capture_of(last_unit);
  Bar("the unit has none", unit_capture != shared.rt_capture_count && shared.rt_capture_surfaces[unit_capture] == 0u && shared.rt_capture_values[unit_capture] == bridge_api::RT_NO_CORNERS);
  // The capture `capture` is `object`'s, three instances with their own words, and their rows behind its corners.
  const auto rows_own = [&](uint32_t capture, const Object& object) {
    const uint32_t first = shared.rt_capture_values[capture];
    if (capture >= shared.rt_capture_count || shared.rt_captures[capture].vertex_count != object.corners * 3 || first == bridge_api::RT_NO_CORNERS) return false;
    const auto words = read_back(material::surfaces.InstanceValues(), first * 4, 12);
    const uint32_t first_row = shared.rt_captures[capture].first_vertex + shared.rt_captures[capture].vertex_count;
    const auto rows = read_back(runtime.objects.captured.Get(), first_row, 12);
    // The next capture starts behind them: over one another, it is the card's order whose write stays.
    bool own = capture + 1 == shared.rt_capture_count || shared.rt_captures[capture + 1].first_vertex >= first_row + 12;
    for (uint32_t instance = 0; instance < 3; ++instance) {
      own = own && words[instance * 4] == std::array{std::bit_cast<uint32_t>(object.number), 0u, instance, 0u}
            && rows[(instance * 4) + 3] == std::array{std::bit_cast<uint32_t>(object.number), std::bit_cast<uint32_t>(static_cast<float>(instance)), 0u, 0u};
    }
    return own;
  };
  const auto captures_end = shared.rt_captures + shared.rt_capture_count;
  Bar("the cart's instances have their own words, and their rows behind its corners",
      rows_own(static_cast<uint32_t>(std::ranges::find(shared.rt_captures, captures_end, cart.corners * 3, &bridge_api::RtCapture::vertex_count) - shared.rt_captures), cart));
  present();
  size_t cart_captures = draw(cart, 0, &bordered, 1, nullptr, 3);
  cart_captures += draw(other_cart, 0, &bordered, 1, nullptr, 3);
  trace();
  Bar("two carts alike have a surface each, and their own words and rows", cart_captures == 2 && shared.rt_moving_surface_count == 2 && rows_own(0, cart) && rows_own(1, other_cart));

  present();
  REQUIRE(draw(flag, 3, &wrapped) == 1);
  trace();
  Bar("a flag alone brings materials", shared.rt_surface_count == 0 && shared.rt_moving_surface_count == 1 && moving_own(flag, wrapped, 1));

  // As the game draws its ropes: instances of one strip.
  present();
  constexpr uint32_t ROPES = 5;
  const uint32_t rope_corners = (rope.corners - 2) * 3;
  REQUIRE(draw(rope, 3, &wrapped, 1, nullptr, ROPES, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP) == 1);
  trace();
  const auto rope_values = read_back(material::surfaces.MovingValues(), material_data.surfaces[bridge_api::RT_SURFACES].first_value * 2, rope_corners * ROPES * 2);
  uint32_t rope_own = 0;
  for (uint32_t corner = 0; corner < rope_corners * ROPES; ++corner) {
    const auto& low = rope_values[size_t{corner} * 2];
    const uint32_t triangle = (corner % rope_corners) / 3;
    rope_own += (low[0] == std::bit_cast<uint32_t>(rope.number) && low[1] - triangle < 3 && low[2] == corner / rope_corners) ? 1u : 0u;
  }
  std::printf("  the rope: %u captures, %u surfaces, %u of %u corners in their place\n", shared.rt_capture_count, shared.rt_moving_surface_count, rope_own, rope_corners * ROPES);
  Bar("a rope's instances have their own corners, a strip's as a list's", rope_own == rope_corners * ROPES && shared.rt_captures[0].vertex_count == rope_corners * ROPES
                                                                             && shared.rt_capture_surfaces[0] == bridge_api::RT_SURFACES + 1
                                                                             && material_data.surfaces[bridge_api::RT_SURFACES].instance_corners == rope_corners);

  // One strip a draw.
  const auto strip = [&](const Object& object, size_t shader, const Look& look, size_t writer = 1) {
    return draw(object, shader, &look, writer, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  };
  // The capture `capture` is `ropes`, a strip each, with one surface of `look`: each has its own corners, places and (`has_words`) words, in their order.
  const auto run_own = [&](uint32_t capture, std::span<const Object> ropes, const Look& look, bool has_words) {
    const uint32_t corners = (ropes[0].corners - 2) * 3;
    const bridge_api::RtCapture& run = shared.rt_captures[capture];
    const uint32_t number = shared.rt_capture_surfaces[capture];
    const uint32_t first_word = shared.rt_capture_values[capture];
    if (capture >= shared.rt_capture_count || run.vertex_count != corners * ropes.size() || run.instances != corners / 3 || number <= bridge_api::RT_SURFACES
        || number - bridge_api::RT_SURFACES > shared.rt_moving_surface_count || (first_word != bridge_api::RT_NO_CORNERS) != has_words) return false;
    // Its runs say that they are ropes (the bare ones have another shader).
    if (((run.flags & bridge_api::RT_ROPE) != 0) != has_words) return false;
    const bridge_api::RtSurface& surface = material_data.surfaces[number - 1];
    if (surface.instance_corners != corners || surface.material >= shared.rt_material_count
        || material_data.materials[surface.material].textures[MATERIAL_MAP_DIFFUSE] != look.Word()) return false;
    const auto corner_values = read_back(material::surfaces.MovingValues(), surface.first_value * 2, run.vertex_count * 2);
    const auto places = read_back(runtime.objects.captured.Get(), run.first_vertex, run.vertex_count);
    const auto words = has_words ? read_back(material::surfaces.InstanceValues(), first_word * 4, static_cast<UINT>(ropes.size() * 4)) : std::vector<std::array<uint32_t, 4>>{};
    for (size_t corner = 0; corner < places.size(); ++corner) {
      const auto& low = corner_values[corner * 2];
      if (low[0] != std::bit_cast<uint32_t>(ropes[corner / corners].number) || low[1] - ((corner % corners) / 3) >= 3 || low[2] != 0
          || !std::ranges::equal(std::span(places[corner]).first(3), std::span(corner_values[(corner * 2) + 1]).first(3))) return false;
    }
    for (size_t word = 0; word < words.size(); ++word) {
      if (words[word] != std::array{std::bit_cast<uint32_t>(ropes[word / 4].number), static_cast<uint32_t>(word % 4), 0u, 0u}) return false;
    }
    return true;
  };

  present();
  size_t rope_captures = 0;
  for (const Object& one : fleet) rope_captures += strip(one, ROPES_AT, wrapped);
  trace();
  size_t first_rope = 0;
  uint32_t own_runs = 0;
  for (uint32_t run = 0; run < tw_test::FLEET.size(); ++run) {
    own_runs += run_own(run, std::span(fleet).subspan(first_rope, tw_test::FLEET[run].ropes), wrapped, true) ? 1u : 0u;
    first_rope += tw_test::FLEET[run].ropes;
  }
  std::printf("  the fleet: %zu ropes, %zu captures, %u surfaces, %u runs right\n", fleet.size(), rope_captures, shared.rt_moving_surface_count, own_runs);
  Bar("a battle's ropes: a surface and a capture for each run of equal ones, each rope's corners, places and words its own",
      rope_captures == tw_test::FLEET.size() && shared.rt_capture_count == tw_test::FLEET.size() && shared.rt_moving_surface_count == tw_test::FLEET.size() && own_runs == tw_test::FLEET.size());
  Bar("none is left without a surface", no_room_lines == 0);

  // Three ropes as long as each other, and what parts the third from two.
  std::array<Object, 3> three = {fleet[0], fleet[1], fleet[2]};
  Object longer = three[2];
  longer.corners += 1;
  struct Parted {
    const char* by = nullptr;
    Object rope;
    size_t shader = ROPES_AT;
    Look look;
  };
  const std::array<Parted, 4> parted = {{
      {"another length", longer, ROPES_AT, wrapped},
      {"another texture", three[2], ROPES_AT, {.view = mirrored.view, .sampler = wrapped.sampler, .address = wrapped.address}},
      {"another sampler", three[2], ROPES_AT, {.view = wrapped.view, .sampler = mirrored.sampler, .address = mirrored.address}},
      {"a shader without instances' words", three[2], BARE_ROPES_AT, wrapped},
  }};
  for (const auto& [by, other, shader, look] : parted) {
    present();
    size_t captures = strip(three[0], ROPES_AT, wrapped);
    captures += strip(three[1], ROPES_AT, wrapped);
    captures += strip(other, shader, look);
    trace();
    Bar(std::format("a rope with {} behind two alike has a surface of its own", by).c_str(),
        captures == 2 && shared.rt_moving_surface_count == 2 && run_own(0, std::span(three).first(2), wrapped, true) && run_own(1, {&other, 1}, look, shader == ROPES_AT));
  }
  // Where a frame has no room for sizes, a rope's capture says none, and its length alone parts the next one from it.
  present();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.other_captures = bridge_api::RT_CAPTURES;
  }
  Object shorter = three[2];
  shorter.corners -= 1;
  size_t three_captures = strip(three[0], ROPES_AT, wrapped);
  three_captures += strip(three[1], ROPES_AT, wrapped);
  three_captures += strip(shorter, ROPES_AT, wrapped);
  trace();
  Bar("nor does a shorter rope go on where a frame has no room for sizes",
      three_captures == 2 && shared.rt_moving_surface_count == 2 && material_data.surfaces[bridge_api::RT_SURFACES].instance_corners == (three[0].corners - 2) * 3
          && material_data.surfaces[bridge_api::RT_SURFACES + 1].instance_corners == (shorter.corners - 2) * 3);
  present();
  three_captures = strip(three[0], ROPES_AT, wrapped);
  three_captures += strip(three[1], ROPES_AT, wrapped);
  {
    // The two tests that no draw above comes to alone: another length parts its captures too, and what takes instances' values its corners. A rope one
    // triangle shorter: as many of its corners as the two hold are two ropes as well, so its instances' values would follow theirs.
    const std::unique_lock lock(runtime.mutex);
    const material::Surfaces::Look look = {.layout = material::Layout::ROPE, .material = material::surfaces.Request().moving_surfaces.back().material};
    const uint32_t corners = (three[0].corners - 2) * 3;
    const auto goes_on = [&](uint32_t instance_corners) { return material::surfaces.MovingGoesOn(look, *material::surfaces.ShadersOf(ROPE_SHADER), instance_corners, instance_corners, runtime.captures); };
    Bar("a surface is shared by equal lengths alone", goes_on(corners) && !goes_on(corners - 3));
    material::surfaces.TakeInstances(1);
    Bar("and not over instances' values that are another's", !goes_on(corners));
  }
  three_captures += strip(three[2], ROPES_AT, wrapped);
  trace();
  Bar("the rope behind those has a surface of its own", three_captures == 2 && run_own(0, std::span(three).first(2), wrapped, true) && run_own(1, std::span(three).last(1), wrapped, true));
  present();
  three_captures = draw(between_house, 0, &wrapped);
  three_captures += strip(three[0], ROPES_AT, wrapped);
  three_captures += strip(three[1], ROPES_AT, wrapped);
  three_captures += draw(between_house, 0, &wrapped);
  three_captures += strip(three[2], ROPES_AT, wrapped);
  trace();
  Bar("a placed draw between two ropes parts them", three_captures == 3 && shared.rt_placement_count == 1 && run_own(1, std::span(three).first(2), wrapped, true) && run_own(2, std::span(three).last(1), wrapped, true));
  present();
  three_captures = 0;
  for (const Object& one : three) three_captures += strip(one, ROPES_AT, wrapped, 4);
  trace();
  Bar("ropes whose shader has constants have a surface each", three_captures == 3 && material_data.surfaces[bridge_api::RT_SURFACES].registers == 1 && run_own(0, std::span(three).first(1), wrapped, true)
                                                                  && run_own(1, std::span(three).subspan(1, 1), wrapped, true) && run_own(2, std::span(three).last(1), wrapped, true));
  present();
  three_captures = strip(three[0], NETS_AT, wrapped);
  three_captures += strip(three[1], NETS_AT, wrapped);
  three_captures += strip(three[2], WIDE_NETS_AT, wrapped);
  trace();
  Bar("a net with another cut-off has a surface of its own", three_captures == 2 && run_own(0, std::span(three).first(2), wrapped, false) && run_own(1, std::span(three).last(1), wrapped, false));

  present();
  three_captures = strip(three[0], BARE_ROPES_AT, wrapped);
  three_captures += strip(three[1], BARE_ROPES_AT, wrapped);
  three_captures += strip(three[2], FLAGS_AT, wrapped);
  trace();
  Bar("a flag as large as the ropes before it, of another layout alone, has a surface of its own",
      three_captures == 2 && material_data.surfaces[bridge_api::RT_SURFACES].material == material_data.surfaces[bridge_api::RT_SURFACES + 1].material
          && run_own(0, std::span(three).first(2), wrapped, false) && run_own(1, std::span(three).last(1), wrapped, false));

  // As one of the interface's small 3D views draws it.
  const Look unseen = look_of(D3D11_TEXTURE_ADDRESS_WRAP, 0xFF90A0B0u);
  const auto materials = [&] {
    const std::unique_lock lock(runtime.mutex);
    return material::surfaces.Request().materials.size();
  };
  present();
  REQUIRE(draw(flag, FLAGS_AT, &wrapped) == 1);
  const size_t materials_before = materials();
  core::internal::host.main_view = [](ID3D11DeviceContext*) { return false; };
  const size_t captures_outside = draw(flag, FLAGS_AT, &unseen);
  const size_t materials_outside = materials();
  core::internal::host.main_view = nullptr;
  Bar("a flag out of the main view is left out and takes no material", captures_outside == 0 && materials_outside == materials_before);
  Bar("CONTROL: in it it does", draw(flag, FLAGS_AT, &unseen) == 1 && materials() == materials_before + 1);
  trace();

  constexpr uint32_t FLAGS = 780;
  constexpr uint32_t FLAGS_FIT = bridge_api::RT_CAPTURES / 4 * 3;
  present();
  uint32_t flag_captures = 0;
  for (uint32_t drawn = 0; drawn < FLAGS; ++drawn) flag_captures += static_cast<uint32_t>(draw(flag, FLAGS_AT, &wrapped));
  trace();
  Bar("780 flags alike: one capture, one surface", flag_captures == 1 && shared.rt_capture_count == 1 && shared.rt_moving_surface_count == 1 && shared.rt_captures[0].vertex_count == FLAGS * flag.corners
                                                       && material_data.surfaces[bridge_api::RT_SURFACES].instance_corners == flag.corners);
  const auto in_turn = [&](uint32_t count) {
    uint32_t captures = 0;
    for (uint32_t drawn = 0; drawn < count; ++drawn) captures += static_cast<uint32_t>(draw(flag, FLAGS_AT, drawn % 2 == 0 ? &wrapped : &mirrored));
    return captures;
  };
  present();
  flag_captures = in_turn(FLAGS);
  const uint32_t behind = in_turn(1) + static_cast<uint32_t>(draw(flag, FLAGS_AT, &wrapped));
  const auto smaller = static_cast<uint32_t>(draw(other_flag, FLAGS_AT, &wrapped));
  trace();
  Bar("780 flags of two looks in turn: 768 captures with a surface, the others joined in one without",
      flag_captures == FLAGS_FIT + 1 && shared.rt_moving_surface_count == FLAGS_FIT && shared.rt_capture_surfaces[FLAGS_FIT - 1] == bridge_api::RT_SURFACES + FLAGS_FIT
          && shared.rt_capture_surfaces[FLAGS_FIT] == 0u);
  Bar("flags behind them join those, and no corner is missing", behind == 0 && shared.rt_captures[FLAGS_FIT].vertex_count == (FLAGS + 2 - FLAGS_FIT) * flag.corners && shared.rt_captures[FLAGS_FIT].instances == flag.corners / 3);
  Bar("a smaller flag behind them has a capture of its own size", smaller == 1 && shared.rt_capture_count == FLAGS_FIT + 2 && shared.rt_capture_surfaces[FLAGS_FIT + 1] == 0u
                                                                      && shared.rt_captures[FLAGS_FIT + 1].vertex_count == other_flag.corners && shared.rt_captures[FLAGS_FIT + 1].instances == other_flag.corners / 3);
  Bar("CONTROL: the log says it once", no_room_lines == 1);
  {
    const std::unique_lock lock(runtime.mutex);
    Bar("the next frame keeps the room of those that no size opened", runtime.other_captures == FLAGS_FIT + 1);
  }
  present();
  flag_captures = in_turn(FLAGS_FIT - 1);
  for (const Object& one : three) flag_captures += static_cast<uint32_t>(strip(one, ROPES_AT, wrapped));
  trace();
  Bar("ropes whose first took the last place share it", flag_captures == FLAGS_FIT && shared.rt_moving_surface_count == FLAGS_FIT && run_own(FLAGS_FIT - 1, three, wrapped, true));
  present();
  flag_captures = in_turn(FLAGS_FIT - 1);
  flag_captures += static_cast<uint32_t>(strip(three[0], NETS_AT, wrapped));
  flag_captures += static_cast<uint32_t>(strip(three[1], WIDE_NETS_AT, wrapped));
  trace();
  Bar("a net that can not go on with the last one there is room for has none", flag_captures == FLAGS_FIT + 1 && shared.rt_moving_surface_count == FLAGS_FIT && run_own(FLAGS_FIT - 1, std::span(three).first(1), wrapped, false)
                                                                                   && shared.rt_capture_surfaces[FLAGS_FIT] == 0u);

  // The unit's cluster set is made on a worker, some frames after its first draw; the flag's would be too.
  std::vector<uint8_t> cluster_data(bridge_api::RT_CLUSTER_DATA_BYTES);
  bridge.cluster_data = cluster_data.data();
  shared.rt_compact_ok = 1;
  for (uint32_t frame = 0; frame < 400 && (frame == 0 || shared.rt_compact_count == 0); ++frame) {
    present();
    draw(flag, 3, &wrapped);
    draw(unit, 2, nullptr);
    trace();
    Sleep(5);
  }
  // Its own set once more, should it have been the later one.
  for (uint32_t frame = 0; frame < 20; ++frame) {
    present();
    draw(flag, 3, &wrapped);
    draw(unit, 2, nullptr);
    trace();
    Sleep(5);
  }
  Bar("CONTROL: the unit is a compact draw", shared.rt_compact_count == 1 && shared.rt_compact[0].instances == 1);
  Bar("the flag stays a capture with its surface", shared.rt_capture_count == 1 && moving_own(flag, wrapped, 1));
  // Room for the unit's 12 vertices and 28 more: not for the flag's 33 corners, but for the 13 vertices of its band.
  for (uint32_t frame = 0; frame < 400 && (frame == 0 || shared.rt_compact_count < 2); ++frame) {
    present();
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.dynamic_vertices = core::internal::MAX_DYNAMIC_VERTICES - 40;
    }
    draw(unit, 2, nullptr);
    draw(flag, 3, &wrapped, 1, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, band_indices.Get());
    trace();
    Sleep(5);
  }
  Bar("a flag without room for its whole triangles is a compact draw", shared.rt_compact_count == 2 && shared.rt_capture_count == 0 && shared.rt_moving_surface_count == 0);
  shared.rt_compact_ok = 0;
  bridge.cluster_data = nullptr;

  // The materials come while the scene stands (USFT, R-2987). The helper's word takes them away and gives them back.
  const auto refuse = [&](bool refused) { shared.rt_room = refused ? bridge_api::RT_ROOM_NO_MATERIALS : 0u; };
  const auto last_key = [&] {
    const std::unique_lock lock(runtime.mutex);
    return runtime.last_key;
  };
  const auto added_of = [&](uint64_t key) {
    const auto end = shared.rt_added_corners + shared.rt_added_count;
    const auto found = std::ranges::find(shared.rt_added_corners, end, key, &bridge_api::RtAddedCorners::key);
    return found != end ? found : nullptr;
  };
  // `object`'s values came once with the last request, beside its draw, and are its own.
  const auto added_own = [&](const Object& object, uint64_t key) {
    const auto* const added = added_of(key);
    return added != nullptr && std::ranges::count(std::span(shared.rt_added_corners).first(shared.rt_added_count), key, &bridge_api::RtAddedCorners::key) == 1
           && added->triangles == object.corners / 3 && values_own(object, capture_of(object), material::surfaces.VertexValues(), added->first_corner, 1);
  };
  struct Stander {
    const Object* object = nullptr;
    size_t shader = 0;
    uint64_t key = 0;
  };
  std::vector<Object> houses;
  for (uint32_t house = 0; house < 12; ++house) houses.push_back(object_of(20.f + static_cast<float>(house), (house + 1) * 3));
  const Object upright_tree = object_of(40.f, 18);
  const Object leaning_tree = object_of(41.f, 21);
  const Object blended_wall = object_of(42.f, 24);
  std::vector<Stander> standing;
  for (const Object& house : houses) standing.push_back({.object = &house, .shader = 0});
  standing.push_back({.object = &upright_tree, .shader = TREES_AT});
  standing.push_back({.object = &leaning_tree, .shader = TREES_AT});
  standing.push_back({.object = &blended_wall, .shader = BLENDS_AT});
  // Each once, the first house twice: the captures it added.
  const auto draw_standing = [&] {
    size_t captured = 0;
    for (Stander& stander : standing) {
      captured += draw(*stander.object, stander.shader, &wrapped);
      stander.key = last_key();
    }
    return captured + draw(houses[0], 0, &mirrored);
  };
  const auto turn_now = [&] {
    uint32_t count = 0;
    for (const Stander& stander : standing) {
      count += (stander.key + runtime.frame) % core::internal::PLACE_TURNS == 0 ? (stander.object == houses.data() ? 2u : 1u) : 0u;
    }
    return count;
  };

  cell = "joins";
  refuse(true);
  present();
  REQUIRE(!material::surfaces.On());
  // The trees' facts are read once the card has them: the leaning one is another mesh from then on.
  const auto facts_read = [&] {
    const std::unique_lock lock(runtime.mutex);
    return std::ranges::count_if(runtime.plants, [](const auto& plant) { return plant.second.read; }) >= 2;
  };
  size_t still_captured = 0;
  // A mesh that came in is placed out of its turn at first: on a busy card the facts come late, and the leaning tree with them.
  // Nor may the next frame, in which the materials come, be the turn of the house drawn twice: its second draw would be placed whatever its values say.
  const auto twice_in_turn_next = [&] { return (standing[0].key + runtime.frame + 1) % core::internal::PLACE_TURNS == 0; };
  uint32_t quiet = 0;
  for (uint32_t frame = 0; frame < 400 && (quiet < 16 || twice_in_turn_next()); ++frame) {
    present();
    still_captured = draw_standing();
    quiet = (still_captured == 0 && facts_read()) ? quiet + 1 : 0;
    trace();
    Sleep(5);
  }
  REQUIRE(still_captured == 0 && !twice_in_turn_next() && shared.rt_added_count == 0 && shared.rt_surface_count == 0);
  cell = "rests";
  Bar("CONTROL: before the materials only those whose turn it is are placed", shared.rt_placement_count == turn_now() && turn_now() < standing.size());
  cell = "joins";
  refuse(false);
  present();
  REQUIRE(material::surfaces.On());
  const size_t meshes_before = runtime.known.size();
  Bar("the scene is not forgotten", !runtime.scene_gone && meshes_before >= standing.size());
  const size_t captured_on_return = draw_standing();
  trace();
  Bar("no capture goes out, and no mesh is new", captured_on_return == 0 && shared.rt_capture_count == 0 && runtime.known.size() == meshes_before);
  uint32_t joined = 0;
  uint32_t with_material = 0;
  for (const Stander& stander : standing) {
    joined += added_own(*stander.object, stander.key) ? 1u : 0u;
    const auto* const placed = placement_of(stander.key);
    with_material += (placed != nullptr && colour_map_of(placed->surface) == wrapped.Word() && held_of(stander.key).corners) ? 1u : 0u;
  }
  std::printf("  %u of %zu got their own values, %u their material; %u in the request\n", joined, standing.size(), with_material, shared.rt_added_count);
  Bar("each gets its own corners' values once", joined == standing.size() && shared.rt_added_count == standing.size());
  Bar("each is drawn with its material in that frame, and holds its values", with_material == standing.size());
  const auto stood_by = [&](uint64_t key) {
    const auto* const added = added_of(key);
    return added != nullptr ? read_back(material::surfaces.VertexValues(), added->first_corner * 2, 1)[0][3] : 0u;
  };
  Bar("a tree's values are those of the copy it stands by", stood_by(standing[12].key) == 11u && stood_by(standing[13].key) == 10u);

  cell = "rests";
  Bar("all of them are placed in that frame, the first house's second draw too, with its own material",
      shared.rt_placement_count == standing.size() + 1 && std::ranges::count(std::span(shared.rt_placements).first(shared.rt_placement_count), standing[0].key, &bridge_api::RtPlacement::key) == 2
          && colour_map_of(shared.rt_placements[shared.rt_placement_count - 1].surface) == mirrored.Word());
  present();
  REQUIRE(draw_standing() == 0);
  trace();
  Bar("the frame after it they rest again, and nothing is sent once more", shared.rt_placement_count == turn_now() && shared.rt_added_count == 0);
  Bar("CONTROL: those that are placed have their material", std::ranges::all_of(std::span(shared.rt_placements).first(shared.rt_placement_count),
                                                                               [](const bridge_api::RtPlacement& placed) { return placed.surface != 0u; }));

  // Nothing but these draws in the frames below: the others stand unseen.
  const auto come_back = [&] {
    refuse(true);
    present();
    refuse(false);
    present();
    REQUIRE(material::surfaces.On());
  };
  cell = "twice";
  come_back();
  REQUIRE(draw(houses[8], 0, &wrapped) == 0);
  for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
    reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(houses[8].vertices.Get())});
  }
  REQUIRE(draw(houses[8], 0, &wrapped) == 1);
  trace();
  Bar("one captured behind its added values is sent once, by its capture", shared.rt_capture_count == 1 && shared.rt_added_count == 0 && corners_own(houses[8]) && held_of(standing[8].key).corners);

  cell = "lost";
  come_back();
  helper_takes = 0;
  REQUIRE(draw(houses[9], 0, &wrapped) == 0);
  runtime.sets_wait = false;
  core::Trace(context.Get(), nullptr, core::Camera{});
  REQUIRE(shared.rt_added_count == 1);
  Bar("a request the helper does not take leaves it without its values", !held_of(standing[9].key).corners);
  helper_takes = 1;
  present();
  REQUIRE(draw(houses[9], 0, &wrapped) == 0);
  trace();
  Bar("the next one brings them again", added_own(houses[9], standing[9].key) && held_of(standing[9].key).corners);

  cell = "whole";
  const Object grass = object_of(43.f, 27);
  const Object bush = object_of(44.f, 30);
  // Whether it is in the scene without its values; at rest between its turns the request says that it was drawn.
  const auto stands_bare = [&](uint64_t key) {
    const auto* const placement = placement_of(key);
    const auto drawn = std::span(shared.rt_drawn).first(shared.rt_drawn_count);
    const std::unique_lock lock(runtime.mutex);
    const auto known = runtime.known.find(key);
    return known != runtime.known.end() && !known->second.gone && !known->second.held.corners
           && (placement != nullptr ? placement->surface == 0u : std::ranges::find(drawn, key) != drawn.end());
  };
  refuse(true);
  uint64_t grass_key = 0;
  size_t came = 0;
  for (uint32_t frame = 0; frame < 8; ++frame) {
    present();
    came += draw(grass, GRASS_AT, &wrapped);
    grass_key = last_key();
    came += draw(bush, BUSHES_AT, &wrapped);
    trace();
  }
  REQUIRE(came >= 2 && shared.rt_capture_count == 0 && stands_bare(grass_key) && stands_bare(last_key()));
  refuse(false);
  present();
  {
    // Room for the grass alone.
    const std::unique_lock lock(runtime.mutex);
    material::surfaces.TakeCorners((bridge_api::RT_VERTEX_VALUES / 4 * 3) - 40);
  }
  const size_t grass_captured = draw(grass, GRASS_AT, &wrapped);
  const size_t bush_captured = draw(bush, BUSHES_AT, &wrapped);
  const uint64_t bush_key = last_key();
  trace();
  Bar("a grass is captured whole once more, over the one that stands", grass_captured == 1 && shared.rt_capture_count == 1 && corners_own(grass)
                                                                           && (shared.rt_captures[0].flags & bridge_api::RT_NEW_MESH) == 0u);
  Bar("without room for both the campaign's plant stands in its place, without a material", bush_captured == 0 && shared.rt_added_count == 0 && stands_bare(bush_key));
  present();
  const size_t grass_again = draw(grass, GRASS_AT, &wrapped);
  const size_t bush_next = draw(bush, BUSHES_AT, &wrapped);
  trace();
  Bar("the plant's turn is the next frame, the grass is not captured again", grass_again == 0 && bush_next == 1 && corners_own(bush) && held_of(grass_key).corners && held_of(bush_key).corners);
  come_back();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.waiting[1] = {.first_frame = runtime.frame, .last_frame = runtime.frame, .triangles = 1};
  }
  const size_t grass_waits = draw(grass, GRASS_AT, &wrapped);
  trace();
  Bar("while others wait for the helper's room it stands in its place", grass_waits == 0 && placement_of(grass_key) != nullptr && placement_of(grass_key)->surface == 0u);
  present();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.waiting.clear();
  }
  const size_t grass_in = draw(grass, GRASS_AT, &wrapped);
  trace();
  Bar("and comes in with its values behind them", grass_in == 1 && corners_own(grass) && held_of(grass_key).corners);

  cell = "share";
  // 3 M corners that stand, twenty meshes of 150,000, and in each frame one more of 450,000 that is new.
  constexpr uint32_t WALL_CORNERS = 150000;
  constexpr uint32_t WALLS = 20;
  constexpr uint32_t NEW_CORNERS = 450000;
  std::vector<uint16_t> many_values(NEW_CORNERS);
  for (size_t index = 0; index < many_values.size(); ++index) many_values[index] = static_cast<uint16_t>(index % MOST_CORNERS);
  const auto many_indices = buffer_of(D3D11_BIND_INDEX_BUFFER, std::span(reinterpret_cast<const uint8_t*>(many_values.data()), many_values.size() * 2));
  std::vector<Object> walls;
  for (uint32_t wall = 0; wall < WALLS; ++wall) {
    walls.push_back(object_of(50.f + static_cast<float>(wall), MOST_CORNERS));
    walls.back().corners = WALL_CORNERS;
  }
  std::vector<uint64_t> wall_keys(WALLS);
  const auto draw_walls = [&] {
    size_t captured = 0;
    for (uint32_t wall = 0; wall < WALLS; ++wall) {
      captured += draw(walls[wall], 0, &wrapped, 1, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, many_indices.Get());
      wall_keys[wall] = last_key();
    }
    return captured;
  };
  const auto walls_with_values = [&] {
    return static_cast<uint32_t>(std::ranges::count_if(wall_keys, [&](uint64_t key) { return held_of(key).corners; }));
  };
  const auto walls_drawn = [&] {
    const std::unique_lock lock(runtime.mutex);
    return std::ranges::all_of(wall_keys, [&](uint64_t key) { return runtime.known.at(key).frame == runtime.frame && !runtime.known.at(key).gone; });
  };
  // The first and the last corners of each that got its values in the last request.
  const auto walls_own = [&] {
    for (uint32_t wall = 0; wall < WALLS; ++wall) {
      const auto* const added = added_of(wall_keys[wall]);
      if (added == nullptr) continue;
      for (const uint32_t first : {0u, WALL_CORNERS - 24}) {
        const auto rows = read_back(material::surfaces.VertexValues(), (added->first_corner + first) * 2, 24 * 2);
        for (uint32_t corner = 0; corner < 24; ++corner) {
          if (rows[size_t{corner} * 2][0] != std::bit_cast<uint32_t>(walls[wall].number) || rows[size_t{corner} * 2][1] != (first + corner) % MOST_CORNERS) return false;
        }
      }
    }
    return true;
  };
  refuse(true);
  present();
  const size_t walls_captured = draw_walls();
  trace();
  REQUIRE(walls_captured == WALLS && shared.rt_capture_count == WALLS);
  refuse(false);
  bool new_ones_in = true;
  bool share_kept = true;
  bool none_missing = true;
  bool their_own = true;
  std::vector<Object> new_ones;
  uint32_t frames = 0;
  for (; frames < 8 && (frames == 0 || walls_with_values() < WALLS); ++frames) {
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.values_budget_time = std::chrono::steady_clock::now() - std::chrono::milliseconds(50);  // the budget's longest frame: 1.5 M triangles
    }
    present();
    new_ones.push_back(object_of(80.f + static_cast<float>(frames), MOST_CORNERS));
    new_ones.back().corners = NEW_CORNERS;
    const size_t again = draw_walls();
    new_ones_in = new_ones_in && draw(new_ones.back(), 0, &wrapped, 1, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, many_indices.Get()) == 1;
    trace();
    uint32_t added_corners = 0;
    for (const auto& added : std::span(shared.rt_added_corners).first(shared.rt_added_count)) added_corners += added.triangles * 3;
    std::printf("  frame %u: %u meshes with %u corners got their values, %u captures\n", frames, shared.rt_added_count, added_corners, shared.rt_capture_count);
    new_ones_in = new_ones_in && shared.rt_capture_values[capture_of(new_ones.back())] != bridge_api::RT_NO_CORNERS;
    share_kept = share_kept && added_corners <= bridge_api::RT_VERTEX_VALUES / 4 * 3;
    none_missing = none_missing && again == 0 && walls_drawn();
    their_own = their_own && walls_own();
  }
  Bar("the new mesh of each frame comes in with its values", new_ones_in);
  Bar("at most three quarters of the list go to those that stand", share_kept);
  Bar("all of them have their values after two frames, their own", frames == 2 && walls_with_values() == WALLS && their_own);
  Bar("none is missing in any of these frames", none_missing);
  come_back();
  bool budget_kept = true;
  uint32_t budget_frames = 0;
  for (; budget_frames < 30 && (budget_frames == 0 || walls_with_values() < WALLS); ++budget_frames) {
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.values_budget_time = std::chrono::steady_clock::now() + std::chrono::hours(1);  // the budget's shortest frame: 125,000 triangles
    }
    present();
    draw_walls();
    trace();
    budget_kept = budget_kept && shared.rt_added_count == std::min(3u, WALLS - (budget_frames * 3));
  }
  Bar("within 30 M triangles a second: three a frame at 240 frames a second", budget_kept && budget_frames == 7 && walls_with_values() == WALLS);

  cell = "pause";
  come_back();
  Bar("CONTROL: the helper's word leaves the scene", !runtime.scene_gone && !runtime.known.empty());
  material::surfaces.row = 0.f;
  present();
  REQUIRE(!material::surfaces.On());
  material::surfaces.row = 1.f;
  present();
  Bar("behind the player's pause it comes in anew", material::surfaces.On() && runtime.scene_gone && runtime.known.empty());
  REQUIRE(draw(houses[0], 0, &wrapped) == 1);
  trace();
  REQUIRE(!runtime.scene_gone);
  ++bridge.restarts;
  present();
  Bar("with another helper too", material::surfaces.On() && runtime.scene_gone && runtime.known.empty());
  // A scene that begins, as rt_core.hpp's own ForgetScene leaves it, and two frames of it.
  const auto begin_scene = [&] {
    {
      const std::unique_lock lock(runtime.mutex);
      material::surfaces.ForgetScene();
      runtime.known.clear();
      runtime.scene_gone = true;
    }
    size_t captured = 0;
    for (uint32_t frame = 0; frame < 2; ++frame) {
      present();
      captured += draw(houses[0], 0, &wrapped);
      trace();
    }
    REQUIRE(captured == 1 && !runtime.scene_gone);
  };
  begin_scene();
  come_back();
  Bar("CONTROL: with the materials on from the scene's start nothing comes in twice, behind the helper's wait neither",
      !runtime.scene_gone && runtime.known.size() == 1 && draw(houses[0], 0, &wrapped) == 0);
  material::surfaces.row = 0.f;
  present();
  begin_scene();
  REQUIRE(!material::surfaces.On());
  material::surfaces.row = 1.f;
  present();
  Bar("asked for the first time in the middle of a battle it comes in anew", material::surfaces.On() && runtime.scene_gone && runtime.known.empty());

  cell = "own";
  // The game's own meshes' capture versions with the values, once by one instance and once by another (turned, scaled, moved otherwise).
  struct Version {
    const char* name = nullptr;
    uint32_t hash = 0;
    int rest = -1;
    std::span<const uint8_t> code;
  };
  const std::array<Version, 14> versions = {{
      {"a rigid object's", OWN_RIGID, -1, __rt_capture_rigid_sm3_values},
      {"a blend's", OWN_BLEND, -1, __rt_capture_rigid_blend_sm3_values},
      {"a branch's along the ground", OWN_BRANCH, 0, __rt_capture_branch_rest_ground_values},
      {"an upright branch's", OWN_BRANCH, 1, __rt_capture_branch_rest_upright_values},
      {"a leaf's along the ground", OWN_LEAF, 0, __rt_capture_leaf_rest_ground_values},
      {"an upright leaf's", OWN_LEAF, 1, __rt_capture_leaf_rest_upright_values},
      {"a campaign tree's", OWN_CAMPAIGN_TREE, -1, __rt_capture_campaign_tree_values},
      {"grass's", OWN_GRASS, -1, __rt_capture_grass_sm4_values},
      {"a campaign plant's", OWN_CAMPAIGN_VEGETATION, -1, __rt_capture_campaign_vegetation_values},
      {"a rigid object's under MSAA", OWN_RIGID_MS, -1, __rt_capture_rigid_sm41_values},
      {"a cut-out's", OWN_CUT_OUT, -1, __rt_capture_rigid_cut_out_sm3_values},
      {"a cut-out's under MSAA", OWN_CUT_OUT_MS, -1, __rt_capture_rigid_cut_out_sm41_values},
      {"a rock's that blends with the ground", OWN_TERRAIN_BLEND, -1, __rt_capture_rigid_terrain_blend_sm3_values},
      {"a blend's in the wind", OWN_WIND_BLEND, -1, __rt_capture_rigid_blend_wind_sm3_values},
  }};
  constexpr UINT OWN_CORNERS = 48;
  std::vector<float> random_values(size_t{16} * 4 * (OWN_CORNERS + 2));
  uint32_t random = 12345;
  for (float& value : random_values) {
    random = (random * 1664525u) + 1013904223u;
    value = static_cast<float>(random >> 16) / 65536.f;
  }
  const auto own_vertices = buffer_of(D3D11_BIND_VERTEX_BUFFER, std::span(reinterpret_cast<const uint8_t*>(random_values.data()), random_values.size() * 4));
  const auto ones = buffer_of(D3D11_BIND_CONSTANT_BUFFER, std::span(reinterpret_cast<const uint8_t*>(random_values.data()), 4096));
  for (const auto& [name, hash, rest, code] : versions) {
    const auto* const made = material::surfaces.ShadersOf(hash);
    REQUIRE(made != nullptr);
    const auto& streamed = (rest >= 0 ? made->rest[static_cast<size_t>(rest)] : made->capture);
    REQUIRE(streamed.output);
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_DESC described = {};
    REQUIRE(SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection))) && SUCCEEDED(reflection->GetDesc(&described)));
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    uint32_t instance_inputs = 0;
    for (UINT input = 0; input < described.InputParameters; ++input) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      REQUIRE(SUCCEEDED(reflection->GetInputParameterDesc(input, &parameter)));
      if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
      const std::string_view semantic = parameter.SemanticName;
      const bool by_instance = (made->layout == material::Layout::BRANCH || made->layout == material::Layout::LEAF)
                                   ? semantic == "TEXCOORD"
                                   : ((semantic == "TEXCOORD" || semantic == "POSITION") && parameter.SemanticIndex != 0);
      instance_inputs += by_instance ? 1u : 0u;
      elements.push_back({.SemanticName = parameter.SemanticName, .SemanticIndex = parameter.SemanticIndex, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                          .InputSlot = by_instance ? 1u : 0u, .AlignedByteOffset = static_cast<UINT>(elements.size() * 16),
                          .InputSlotClass = by_instance ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA, .InstanceDataStepRate = by_instance ? 1u : 0u});
    }
    REQUIRE(elements.size() <= 16 && instance_inputs != 0);
    ComPtr<ID3D11InputLayout> own_layout;
    REQUIRE(SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), &own_layout)));
    // The instances' rows behind the vertices'.
    const std::array<ID3D11Buffer*, 2> sources = {own_vertices.Get(), own_vertices.Get()};
    constexpr std::array<UINT, 2> STRIDES = {16 * 16, 16 * 16};
    constexpr std::array<UINT, 2> OFFSETS = {0, OWN_CORNERS * 16 * 16};
    std::array<std::vector<std::array<uint32_t, 4>>, 2> words;
    for (UINT instance = 0; instance < 2; ++instance) {
      const std::array<ID3D11Buffer*, 2> targets = {runtime.objects.captured.Get(), material::surfaces.VertexValues()};
      const std::array<UINT, 2> places = {0, instance * OWN_CORNERS * bridge_api::RT_VERTEX_VALUE_BYTES};
      const std::array<ID3D11Buffer*, 4> constants = {ones.Get(), ones.Get(), ones.Get(), ones.Get()};
      context->IASetInputLayout(own_layout.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->IASetVertexBuffers(0, 2, sources.data(), STRIDES.data(), OFFSETS.data());
      context->VSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
      context->VSSetShader(streamed.shader.Get(), nullptr, 0);
      context->GSSetShader(streamed.output.Get(), nullptr, 0);
      context->SOSetTargets(2, targets.data(), places.data());
      context->DrawInstanced(OWN_CORNERS, 1, 0, instance);
      context->ClearState();
      words[instance] = read_back(material::surfaces.VertexValues(), instance * OWN_CORNERS * 2, OWN_CORNERS * 2);
    }
    const bool written = std::ranges::any_of(words[0], [](const auto& row) { return row != std::array<uint32_t, 4>{}; }) && words[0][0] != words[0][2];
    if (material::OwnCorners(made->layout)) {
      Bar(std::format("{} words are the same by either instance", name).c_str(), written && words[0] == words[1]);
    } else {
      Bar(std::format("CONTROL: {} are not", name).c_str(), written && words[0] != words[1]);
    }
  }

  cell = "refused";
  // A house captured again (its buffer replaced) whose second capture the helper had no room for: what its record says of its corners' values then.
  const auto after_refusal = [&](const Object& object, const Look* first, const Look* second) {
    present();
    REQUIRE(draw(object, 0, first) == 1);
    trace();
    const uint64_t key = shared.rt_captures[0].key;
    REQUIRE(shared.rt_capture_count == 1 && held_of(key).corners == (first != nullptr));
    present();
    for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
      reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(object.vertices.Get())});
    }
    REQUIRE(draw(object, 0, second) == 1);
    trace();
    REQUIRE(shared.rt_capture_count == 1 && shared.rt_captures[0].key == key && held_of(key).corners == (second != nullptr));
    shared.rt_refused[0] = {.key = key, .frame = shared.rt_frame, .stands = 1};
    shared.rt_room = 1u << bridge_api::RT_ROOM_REFUSED_SHIFT;
    present();
    const bool corners = held_of(key).corners;
    // As long as one waits for room each new house waits behind it (rt_core.hpp WaitsForRoom). Not drawn any more it leaves the list, and the
    // helper's count of refusals starts anew.
    for (uint64_t frame = 0; frame < twattila::kept_casters::UNSEEN_FRAMES; ++frame) present();
    REQUIRE(runtime.waiting.empty());
    shared.rt_room = shared.rt_refused_read = 0;
    return corners;
  };
  Bar("without values, then with them, refused: it has none", !after_refusal(refused_house, nullptr, &wrapped));
  Bar("with values, then without, refused: it has them still", after_refusal(kept_house, &wrapped, nullptr));

  cell = "let_go";
  {
    // What the helper still has to do, the oldest first: the frame, the number and the handles as each request had them.
    struct OnWay {
      uint32_t frame = 0;
      uint32_t generation = 0;
      std::array<uint64_t, 4> handles = {};
    };
    std::deque<OnWay> on_way;
    constexpr size_t BEHIND = 16;  // the helper's own limit (main.cpp MAX_PENDING)
    ComPtr<ID3D11Device> opener;   // the helper's side
    ComPtr<ID3D11DeviceContext> opener_context;
    REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &opener, nullptr, &opener_context)));
    const auto opens = [&](uint64_t handle) {
      ComPtr<ID3D11Buffer> buffer;
      const bool opened = SUCCEEDED(opener->OpenSharedResource(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)), IID_PPV_ARGS(&buffer)));
      // D3D11 destroys what was released at a Flush: without one the handle lives on by this device alone [REF: ID3D11DeviceContext::Flush, Remarks].
      buffer.Reset();
      opener_context->Flush();
      return opened;
    };
    // D3D11 destroys what was let go behind the card's work.
    const auto wait_idle = [&] {
      const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_EVENT};
      ComPtr<ID3D11Query> done;
      REQUIRE(SUCCEEDED(device->CreateQuery(&desc, &done)));
      context->End(done.Get());
      BOOL reached = FALSE;
      while (context->GetData(done.Get(), &reached, sizeof(reached), 0) != S_OK) Sleep(0);
    };
    uint32_t named = 0;
    uint32_t not_opened = 0;
    // The helper does its oldest request.
    const auto pass = [&] {
      const OnWay oldest = on_way.front();
      on_way.pop_front();
      if (oldest.handles[0] != 0) {
        ++named;
        not_opened += std::ranges::all_of(oldest.handles, opens) ? 0u : 1u;
      }
      std::atomic_ref(shared.rt_trace_frame).store(oldest.frame, std::memory_order_release);
    };
    // A frame of the game with a flag, whose surface makes each request with materials name the buffers. Whether they stood behind its present.
    const auto frame = [&](bool refuses, const Object* house = nullptr) {
      shared.rt_room = (shared.rt_room & ~bridge_api::RT_ROOM_NO_MATERIALS) | (refuses ? bridge_api::RT_ROOM_NO_MATERIALS : 0u);
      present();
      const bool there = material::surfaces.VertexValues() != nullptr;
      REQUIRE(draw(flag, 3, &wrapped) == 1);
      if (house != nullptr) draw(*house, 0, &wrapped);
      runtime.sets_wait = false;
      core::Trace(context.Get(), nullptr, core::Camera{});
      REQUIRE(shared.rt_frame == static_cast<uint32_t>(runtime.frame));
      on_way.push_back({.frame = shared.rt_frame, .generation = shared.rt_values_generation,
                        .handles = {shared.rt_vertex_values, shared.rt_instance_values, shared.rt_material_constants, shared.rt_moving_values}});
      wait_idle();
      return there;
    };
    const auto fill = [&](size_t count) {
      while (on_way.size() < count) frame(false);
      REQUIRE(std::ranges::all_of(on_way, [](const OnWay& request) { return request.handles[0] != 0; }));
      return on_way.back().frame;
    };
    // From here on without materials, the helper one request on in each frame, until the buffers are gone; then what is left of the way. The
    // frame the helper was done with in the first present without them.
    const auto until_gone = [&](bool refuses) {
      uint32_t frames = 0;
      while (frames < BEHIND * 3 && frame(refuses)) {
        ++frames;
        if (!on_way.empty()) pass();
      }
      const uint32_t done = shared.rt_trace_frame;
      std::printf("  %u frames without materials had them, gone with the helper done with frame %u\n", frames, done);
      return frames < BEHIND * 3 ? done : 0u;
    };
    const auto drain = [&] {
      while (!on_way.empty()) pass();
      const bool all = not_opened == 0 && named != 0;
      std::printf("  %u requests named the buffers, %u did not find them\n", std::exchange(named, 0), std::exchange(not_opened, 0));
      return all;
    };

    // The word comes with the way full.
    frame(false, &first_house);
    const uint64_t first_key = last_key();
    uint32_t last_named = fill(BEHIND);
    const uint32_t generation = shared.rt_values_generation;
    const uint64_t handle = shared.rt_vertex_values;
    std::printf("  the word comes with %zu requests on their way, frames %u to %u\n", on_way.size(), on_way.front().frame, last_named);
    Bar("they go in the first present behind the last request that named them", until_gone(true) == last_named);
    Bar("a request sent under the word names none", shared.rt_values_generation == 0 && shared.rt_vertex_values == 0);
    bool gone = false;
    for (uint32_t tries = 0; tries < 100 && !gone; ++tries) {
      wait_idle();
      gone = !opens(handle);
      if (!gone) Sleep(20);
    }
    Bar("CONTROL: nobody can open them then", gone);
    Bar("every request found the buffers it named", drain());

    REQUIRE(frame(false, &first_house) && last_key() == first_key);
    Bar("the word gone: new ones under the next number", shared.rt_values_generation == generation + 1 && opens(shared.rt_vertex_values));
    Bar("the house that stands gets its values in the new ones", added_own(first_house, first_key));

    // The word goes again before the last request is done.
    fill(BEHIND / 2);
    ID3D11Buffer* const before = material::surfaces.VertexValues();
    bool kept = true;
    for (uint32_t index = 0; index < 3; ++index) kept = frame(true) && kept;
    kept = frame(false) && kept;
    Bar("a short word: the same buffers under the same number", kept && material::surfaces.VertexValues() == before && shared.rt_values_generation == generation + 1);
    Bar("a short word: every request found them", drain());

    // The helper has a new scene in front of the requests that still wait (a stall's end: main.cpp scene_resumes).
    last_named = fill(BEHIND / 2);
    ++shared.rt_device;
    Bar("a new scene's number lets nothing go", until_gone(true) == last_named);
    Bar("a new scene: every request found them", drain());

    // The player's row.
    REQUIRE(frame(false));
    last_named = fill(BEHIND / 2);
    material::surfaces.row = 0.f;
    Bar("the row off: the same", until_gone(false) == last_named);
    Bar("the row off: every request found them", drain());
    material::surfaces.row = 1.f;
    Bar("the row on: new ones", frame(false) && shared.rt_values_generation == generation + 3);
    Bar("the row on: every request found them", drain());
  }

  {
  target = true;  // the leaves and the grass are G-buffer draws, but for the blended ones
  const Object leaf = object_of(5000.f, 12);
  const Object grass = object_of(5001.f, 15);
  const Object other_leaf = object_of(5002.f, 18);
  const Object tree = object_of(5003.f, 21);
  const Object pair = object_of(5004.f, 24);
  const Object swaying = object_of(5005.f, 27);
  const Object losing = object_of(5006.f, 30);
  cell = "blended";
  masks_given_up();  // `let_go` had a new scene, with which the wait begins again
  for (size_t writer = SOLID_LEAF; writer < BLENDED_OTHER; ++writer) {
    std::vector<uint8_t> code;
    for (const char* model : {"4_0", "5_0"}) {
      std::ifstream file(std::format("{}\\0x{:08X}.ps_{}.cso", arguments[2], WRITER_HASHES[writer], model), std::ios::binary);
      code.insert(code.end(), std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    REQUIRE(!code.empty());
    reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
    const reshade::api::pipeline_subobject part = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = &desc};
    pipeline::PipelineInfo info = {.device = &device_proxy};
    info.shader_details = writers[writer].shader_details;
    material::internal::OnInitPipeline(&info, 1, &part);
  }
  make(RECORDED[2].inputs, leaf_layout.Get());
  {
    const std::unique_lock lock(runtime.mutex);
    core::internal::ForgetWaiting();
  }
  const auto weather_of = [&](float value) {
    std::array<float, 1024> constants;
    constants.fill(value);
    return buffer_of(D3D11_BIND_CONSTANT_BUFFER, bytes_of(constants));
  };
  weather = weather_of(0.25f);
  struct LeafDraw {
    const Object& object;
    size_t shader = 0;
    size_t writer = 0;
    UINT instances = 1;
  };
  bool all_placed = false;  // the camera moves: no mesh rests its turn
  const auto draw_leaves = [&](std::initializer_list<LeafDraw> draws) {
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.camera_moving = all_placed;
    }
    for (const LeafDraw& leaves : draws) draw(leaves.object, leaves.shader, &wrapped, leaves.writer, leaf_layout.Get(), leaves.instances);
  };
  // A frame: what is drawn before its trace, and behind it. What the trace asked for stays in `shared`.
  const auto leaf_frame = [&](std::initializer_list<LeafDraw> before, std::initializer_list<LeafDraw> behind) {
    present();
    draw_leaves(before);
    trace();
    draw_leaves(behind);
  };
  // The snow in the frame's values of the last request.
  const auto snow = [&] {
    ComPtr<ID3D11Buffer> constants;
    REQUIRE(SUCCEEDED(device->OpenSharedResource(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(shared.rt_material_constants)), IID_PPV_ARGS(&constants))));
    return std::bit_cast<float>(read_back(constants.Get(), bridge_api::RT_FRAME_CONSTANTS_FIRST / 16, 1)[0][bridge_api::RT_FRAME_SNOW]);
  };
  REQUIRE(material::FindMap(WRITER_HASHES[SOLID_LEAF])->constants[static_cast<size_t>(material::Constant::SNOW)].slot != material::NO_SLOT);
  if (asked_cell == "recording") {
    cell = "recording";
    leaf_frame({}, {{leaf, NEAR_LEAF, BLENDED_LEAF}});
    leaf_frame({}, {});
    Bar("a blended leaf behind the trace is not in the next request", shared.rt_capture_count == 0);
    leaf_frame({{leaf, FAR_LEAF, SOLID_LEAF}}, {});
    Bar("CONTROL: the G-buffer's leaf is in its frame's", shared.rt_capture_count == 1);
    end();
  }
  leaf_frame({}, {{other_leaf, NEAR_LEAF, BLENDED_OTHER}, {other_leaf, FAR_LEAF, SOLID_LEAF}});
  leaf_frame({}, {});
  Bar("CONTROL: another blended shader, or a G-buffer leaf behind the trace: nothing in the next frame", shared.rt_capture_count == 0 && shared.rt_placement_count == 0);
  leaf_frame({}, {{leaf, NEAR_LEAF, BLENDED_LEAF}, {grass, NEAR_GRASS, BLENDED_GRASS}});
  Bar("nor do the blended ones change their own frame's request", shared.rt_capture_count == 0 && shared.rt_placement_count == 0);
  leaf_frame({}, {});
  Bar("the leaf and the grass stand in the next frame's request", shared.rt_capture_count == 2);
  for (const auto& [object, writer, flags] : {std::tuple{&leaf, SOLID_LEAF, bridge_api::RT_FOLIAGE}, std::tuple{&grass, SOLID_GRASS, bridge_api::RT_FOLIAGE | bridge_api::RT_GRASS}}) {
    const char* const name = (object == &leaf ? "the leaf" : "the grass");
    const uint32_t capture = capture_of(*object);
    Bar(std::format("{}'s corners are its own", name).c_str(), corners_own(*object) && (shared.rt_captures[capture].flags & flags) == flags);
    const uint32_t record = (capture != shared.rt_capture_count ? material_of(shared.rt_capture_surfaces[capture]) : UINT32_MAX);
    Bar(std::format("{} has its G-buffer shader's form and its own colour map", name).c_str(),
        record < shared.rt_material_count && material_data.materials[record].form == material::FormOf(WRITER_HASHES[writer]) && material_data.materials[record].form != MATERIAL_KIND_FLOOR
            && material_data.materials[record].textures[MATERIAL_MAP_DIFFUSE] == wrapped.Word());
  }
  Bar("CONTROL: the snow is the blended draws', where no other draw came", snow() == 0.25f);
  leaf_frame({}, {{leaf, NEAR_LEAF, BLENDED_LEAF}});
  weather = weather_of(0.75f);
  leaf_frame({{other_leaf, FAR_LEAF, SOLID_LEAF}}, {});
  std::printf("  the snow %.2f, %u captures, %u placed, %u surfaces\n", snow(), shared.rt_capture_count, shared.rt_placement_count, shared.rt_surface_count);
  Bar("the snow is the frame's own, not that of the draws behind the last trace", snow() == 0.75f);
  leaf_frame({}, {{tree, NEAR_LEAF, BLENDED_LEAF}});
  present();
  const auto taken = [&] {
    const std::unique_lock lock(runtime.mutex);
    return runtime.captures.size();
  };
  const size_t kept = taken();
  present();
  Bar("a frame without a trace takes them along to its end", kept == 1 && taken() == 0);

  cell = "crosses";
  const auto told = [&](uint64_t key) {
    const auto end = shared.rt_drawn + shared.rt_drawn_count;
    return placement_of(key) != nullptr || std::find(shared.rt_drawn, end, key) != end;
  };
  leaf_frame({{tree, FAR_LEAF, SOLID_LEAF}}, {});
  REQUIRE(shared.rt_capture_count == 1);
  const uint64_t tree_key = shared.rt_captures[0].key;
  const uint32_t far_material = material_of(shared.rt_capture_surfaces[0]);
  all_placed = true;
  leaf_frame({}, {{tree, NEAR_LEAF, BLENDED_LEAF}});
  leaf_frame({}, {});
  Bar("near it is the same mesh, not captured again", shared.rt_capture_count == 0 && placement_of(tree_key) != nullptr);
  Bar("with the same material", placement_of(tree_key) != nullptr && material_of(placement_of(tree_key)->surface) == far_material && far_material != UINT32_MAX);
  all_placed = false;
  leaf_frame({{tree, FAR_LEAF, SOLID_LEAF}}, {});
  uint32_t missed = 0;
  uint32_t captured_again = 0;
  constexpr std::array<bool, 14> IS_NEAR = {false, true, true, true, true, true, false, false, false, true, false, true, false, false};
  for (const bool is_near : IS_NEAR) {
    if (is_near) {
      leaf_frame({}, {{tree, NEAR_LEAF, BLENDED_LEAF}});
    } else {
      leaf_frame({{tree, FAR_LEAF, SOLID_LEAF}}, {});
    }
    missed += (told(tree_key) ? 0u : 1u);
    captured_again += shared.rt_capture_count;
  }
  std::printf("  there and back in %zu frames: %u without the tree, %u captures\n", IS_NEAR.size(), missed, captured_again);
  Bar("there and back it is told in each frame, and never captured again", missed == 0 && captured_again == 0);
  all_placed = true;
  const auto whole = [&](uint64_t key) { return placement_of(key) != nullptr && (placement_of(key)->flags & bridge_api::RT_PLACE_WHOLE) != 0u; };
  leaf_frame({{pair, FAR_LEAF, SOLID_LEAF, 2}, {warm_up, 0, 1, 2}}, {});
  const uint64_t pair_key = shared.rt_captures[capture_of(pair)].key;
  leaf_frame({{warm_up, 0, 1, 2}}, {});
  REQUIRE(shared.rt_placement_count == 1);
  const uint64_t house_key = shared.rt_placements[0].key;
  for (uint32_t frame = 0; frame < 3; ++frame) leaf_frame({{pair, FAR_LEAF, SOLID_LEAF, 2}, {warm_up, 0, 1, 2}}, {});
  Bar("CONTROL: two trees where they were are all of their mesh", whole(pair_key) && whole(house_key));
  camera.position[0] += 0.1f;
  leaf_frame({{pair, FAR_LEAF, SOLID_LEAF, 1}, {warm_up, 0, 1, 1}}, {{pair, NEAR_LEAF, BLENDED_LEAF, 1}});
  Bar("one of them crosses: the other alone is not all of them", placement_of(pair_key) != nullptr && !whole(pair_key));
  Bar("CONTROL: a house whose second one went is", whole(house_key));
  leaf_frame({{pair, FAR_LEAF, SOLID_LEAF, 1}}, {{pair, NEAR_LEAF, BLENDED_LEAF, 1}});
  uint32_t pair_instances = 0;
  for (uint32_t placement = 0; placement < shared.rt_placement_count; ++placement) {
    pair_instances += (shared.rt_placements[placement].key == pair_key ? shared.rt_placements[placement].instances : 0u);
  }
  Bar("in the next frame both are placed, all of their mesh", pair_instances == 2 && whole(pair_key));
  camera.position[0] += 0.1f;
  leaf_frame({{pair, FAR_LEAF, SOLID_LEAF, 1}}, {{pair, NEAR_LEAF, BLENDED_LEAF, 2}});
  Bar("one crosses as another comes into view: as many as before are not all of them", placement_of(pair_key) != nullptr && !whole(pair_key));
  leaf_frame({}, {{pair, NEAR_LEAF, BLENDED_LEAF, 1}});
  leaf_frame({}, {{pair, NEAR_LEAF, BLENDED_LEAF, 1}});
  Bar("CONTROL: where the camera stands, one fewer (another level of detail by the zoom) is all of them", whole(pair_key));
  // The frame without a trace takes the near one of the frame before along to its end.
  present();
  leaf_frame({{pair, FAR_LEAF, SOLID_LEAF, 1}}, {});
  Bar("nor is the far one after a frame without a trace, which lost the near one", placement_of(pair_key) != nullptr && !whole(pair_key));
  all_placed = false;

  cell = "late_rests";
  uint32_t near_missed = 0;
  uint32_t still_told = 0;
  for (uint32_t phase = 0; phase < core::internal::PLACE_TURNS; ++phase) {
    for (uint32_t frame = 0; frame < 9; ++frame) leaf_frame({{pair, FAR_LEAF, SOLID_LEAF, 1}}, {{pair, NEAR_LEAF, BLENDED_LEAF, 1}});
    for (uint32_t frame = 0; frame < 6; ++frame) {
      leaf_frame({}, {{pair, NEAR_LEAF, BLENDED_LEAF, 1}});
      near_missed += (told(pair_key) ? 0u : 1u);
    }
    // 18 and 19 frames a phase by turns: the far one goes in each of the four turns.
    for (uint32_t frame = 0; frame < 3 + (phase & 1u); ++frame) leaf_frame({}, {});
    still_told += (told(pair_key) ? 1u : 0u);
  }
  std::printf("  the far tree gone in %u phases: %u frames without the near one\n", static_cast<uint32_t>(core::internal::PLACE_TURNS), near_missed);
  Bar("the far tree goes, the near one is told in each frame", near_missed == 0);
  Bar("CONTROL: both gone, it is not", still_told == 0);
  present();
  trace();
  {
    const std::unique_lock lock(runtime.mutex);
    auto& mesh = runtime.known.at(pair_key);
    mesh.gone = true;
    mesh.captured_again = false;
    mesh.reshaped = true;
    runtime.waiting[pair_key] = {.first_frame = runtime.frame, .last_frame = runtime.frame, .triangles = 1};
    runtime.granted.insert(pair_key);
  }
  draw_leaves({{pair, NEAR_LEAF, BLENDED_LEAF}});
  {
    const std::unique_lock lock(runtime.mutex);
    Bar("a leaf captured behind the trace waits for the next request's answer", runtime.captures.size() == 1 && runtime.waiting.at(pair_key).asked_frame == runtime.frame + 1);
    core::internal::ForgetWaiting();
  }
  leaf_frame({}, {});
  REQUIRE(shared.rt_capture_count == 1);

  cell = "room";
  bridge.cluster_data = cluster_data.data();
  shared.rt_compact_ok = 1;
  // As the unit's above: its cluster set is made on a worker.
  for (uint32_t frame = 0; frame < 400 && (frame == 0 || shared.rt_compact_count == 0); ++frame) {
    leaf_frame({{swaying, FAR_LEAF, SOLID_LEAF}}, {});
    Sleep(5);
  }
  REQUIRE(shared.rt_compact_count == 1);
  const uint64_t far_set = shared.rt_compact[0].set;
  const auto counts = [&] {
    const std::unique_lock lock(runtime.mutex);
    return std::array{runtime.dynamic_vertices, runtime.dynamic_triangles, runtime.dynamic_clusters, runtime.tree_vertices, runtime.tree_corners, runtime.tree_asked};
  };
  leaf_frame({{swaying, FAR_LEAF, SOLID_LEAF}}, {});
  const auto of_leaf = counts();
  leaf_frame({}, {{swaying, NEAR_LEAF, BLENDED_LEAF}});
  constexpr std::array<uint32_t, 6> NOTHING = {};
  Bar("the leaf behind the trace takes nothing of its own frame's room", std::ranges::find(of_leaf, 0u) == of_leaf.end() && counts() == NOTHING);
  present();
  Bar("but of the next one's, as before the trace", counts() == of_leaf);
  trace();
  Bar("it sways there with the far leaf's cluster set, not sent again", shared.rt_compact_count == 1 && shared.rt_compact[0].set == far_set && shared.rt_new_set_count == 0);
  present();
  Bar("CONTROL: the frame after that begins empty", counts() == NOTHING);
  trace();
  shared.rt_compact_ok = 0;
  bridge.cluster_data = nullptr;

  cell = "loses";
  leaf_frame({}, {{losing, NEAR_LEAF, BLENDED_LEAF}});
  shared.rt_room |= bridge_api::RT_ROOM_NO_MATERIALS;
  leaf_frame({}, {});
  Bar("materials switched off behind it: the late leaf is in no request", !material::surfaces.On() && shared.rt_capture_count == 0);
  shared.rt_room &= ~bridge_api::RT_ROOM_NO_MATERIALS;
  leaf_frame({}, {{losing, NEAR_LEAF, BLENDED_LEAF}});
  leaf_frame({}, {});
  Bar("materials again: it comes in with its corners", material::surfaces.On() && shared.rt_capture_count == 1 && corners_own(losing));

  cell = "layers";
  {
    namespace layers = twattila::see_through_capture;
    const auto& scene = layers::internal::drawn;
    const auto left_out = [&](layers::LeftOut reason) { return scene.left_out[static_cast<size_t>(reason)]; };
    auto& bridge = bridge_api::bridge;
    Bar("not asked for: no draw of all these is taken, no buffer made", scene.draws.empty() && !layers::internal::buffers.corners && scene.left_out == decltype(scene.left_out){});
    layers::Install(true);
    leaf_frame({}, {{leaf, NEAR_LEAF, BLENDED_LEAF}});
    Bar("no textures for the answer: left out, no buffer", left_out(layers::LeftOut::NO_BUFFERS) == 1 && !layers::LastDrawTaken() && !layers::internal::buffers.corners);
    const D3D11_TEXTURE2D_DESC answer_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&answer_desc, nullptr, bridge.rt_see_through.texture.ReleaseAndGetAddressOf())));
    layers::OnPresent();
    // Each draw streamed as it is drawn: its corners, their values, its instances' words and its constants at the places its record names.
    const auto taken_whole = [&](uint32_t number, const Object& object, uint32_t instances, float constant) {
      if (scene.draws.size() <= number) return false;
      const auto& taken = scene.draws[number];
      const auto& surface = scene.surfaces[number];
      const uint32_t corners = object.corners * instances;
      if (taken.corners != corners || surface.first_value != taken.first_corner || surface.instance_corners != object.corners) return false;
      if (!values_own(object, number, layers::internal::buffers.values.Get(), taken.first_corner, instances)) return false;
      const auto places = read_back(layers::internal::buffers.corners.Get(), taken.first_corner, corners);
      const auto words = read_back(layers::internal::buffers.values.Get(), taken.first_corner * 2, corners * 2);
      const auto rows = read_back(material::surfaces.InstanceValues(), taken.first_instance * 4, instances * 4);
      const auto constants = read_back(material::surfaces.constants_.Get(), surface.constants_first, surface.registers);
      uint32_t wrong = 0;
      for (uint32_t corner = 0; corner < corners; ++corner) {
        for (size_t axis = 0; axis < 3; ++axis) wrong += places[corner][axis] != words[(size_t{corner} * 2) + 1][axis] ? 1u : 0u;
      }
      for (uint32_t row = 0; row < rows.size(); ++row) wrong += (rows[row][0] != std::bit_cast<uint32_t>(object.number) || rows[row][1] != row % 4 || rows[row][2] != row / 4) ? 1u : 0u;
      for (const auto& reg : constants) wrong += std::ranges::count_if(reg, [&](uint32_t word) { return word != std::bit_cast<uint32_t>(constant); });
      std::printf("  layer %u: %u corners from %u, instances from %u, %u registers from %u, %u words wrong\n", number, taken.corners, taken.first_corner, taken.first_instance, surface.registers,
                  surface.constants_first, wrong);
      return wrong == 0 && surface.registers != 0;
    };
    pipeline_kept = true;
    weather = weather_of(0.25f);
    leaf_frame({}, {{pair, NEAR_LEAF, BLENDED_LEAF, 2}});
    const bool taken_leaf = layers::LastDrawTaken();
    weather = weather_of(0.5f);
    draw_leaves({{grass, NEAR_GRASS, BLENDED_GRASS, 3}});
    Bar("a leaf's draw of two instances and a grass one of three, as drawn", taken_leaf && layers::LastDrawTaken() && scene.draws.size() == 2 && taken_whole(0, pair, 2, 0.25f) && taken_whole(1, grass, 3, 0.5f));
    Bar("all that the game had bound stands behind them", pipeline_kept);
    const std::vector<bridge_api::RtLayerDraw> drawn(scene.draws);
    const auto request = [&] {
      const bool traced = bridge_api::TraceLate(context.Get(), {.frame = runtime.frame, .size = {WIDTH, HEIGHT}, .layer = bridge_api::RT_LATE_SEE_THROUGH, .see_through_layers = 4, .layers = layers::Scene()});
      layers::EndScene();
      return traced;
    };
    const uint32_t moving_before = shared.rt_moving_surface_count;
    const uint32_t surfaces_before = shared.rt_surface_count;
    const bool traced = request();
    const auto same_draw = [](const bridge_api::RtLayerDraw& a, const bridge_api::RtLayerDraw& b) { return std::memcmp(&a, &b, sizeof(a)) == 0; };
    Bar("the request names them, their surfaces and materials, and leaves the trace's own counts", traced && shared.rt_layer_draw_count == 2 && shared.rt_layer_corner_count == (pair.corners * 2) + (grass.corners * 3)
        && std::ranges::equal(drawn, std::span(shared.rt_layer_draws).first(2), same_draw) && shared.rt_layer_corners != 0 && shared.rt_layer_values != 0 && shared.rt_layer_generation == 1
        && material_data.surfaces[bridge_api::RT_SURFACES].instance_corners == pair.corners && material_data.surfaces[bridge_api::RT_SURFACES + 1].instance_corners == grass.corners
        && material_data.surfaces[bridge_api::RT_SURFACES + 1].material < shared.rt_material_count && shared.rt_moving_surface_count == moving_before && shared.rt_surface_count == surfaces_before);
    draw_leaves({{grass, NEAR_GRASS, BLENDED_GRASS}});
    Bar("the next scene starts at the buffers' start", scene.draws.size() == 1 && scene.draws[0].first_corner == 0);
    bridge.rt_late_tint.texture = bridge.rt_see_through.texture;
    Bar("a request for a solid surface names no layer", bridge_api::TraceLate(context.Get(), {.frame = runtime.frame, .size = {WIDTH, HEIGHT}}) && shared.rt_layer_draw_count == 0);
    bridge.rt_late_tint = {};

    // No room for the draw, its corners or its instances: that one is left out, the others stay.
    auto& open_scene = layers::internal::drawn;
    const auto refused = [&](const char* what) {
      const auto before = scene.draws.size();
      const uint32_t left = left_out(layers::LeftOut::NO_ROOM);
      draw_leaves({{pair, NEAR_LEAF, BLENDED_LEAF, 2}});
      Bar(what, !layers::LastDrawTaken() && scene.draws.size() == before && left_out(layers::LeftOut::NO_ROOM) == left + 1);
    };
    open_scene.corners = bridge_api::RT_LAYER_CORNERS - (pair.corners * 2) + 3;
    refused("a corner too many");
    open_scene.corners = 0;
    open_scene.instances = bridge_api::RT_LAYER_INSTANCES - 1;
    refused("an instance too many");
    open_scene.instances = 0;
    open_scene.draws.resize(bridge_api::RT_LAYER_DRAWS);
    refused("a draw too many");
    layers::EndScene();
    open_scene.corners = bridge_api::RT_LAYER_CORNERS - (pair.corners * 2);
    draw_leaves({{pair, NEAR_LEAF, BLENDED_LEAF, 2}});
    Bar("CONTROL: the last that fits is taken, to the buffer's end", layers::LastDrawTaken() && taken_whole(0, pair, 2, 0.5f));
    layers::EndScene();
    bridge.opening.active = true;
    draw_leaves({{leaf, NEAR_LEAF, BLENDED_LEAF}});
    bridge.opening.active = false;
    Bar("while the helper opens nothing is written", !layers::LastDrawTaken() && scene.draws.empty() && left_out(layers::LeftOut::HELPER_BUSY) == 1);
    for (uint32_t frame = 0; frame <= 601; ++frame) layers::OnPresent();
    Bar("600 frames without a draw: the buffers go", !layers::internal::buffers.corners);
    if (!core::internal::InPieces()) {
      // As from the game's start: the buffer of the way without pieces is not there.
      const std::unique_lock lock(runtime.mutex);
      core::internal::host.corner_pieces = true;
      runtime.objects.captured.Reset();
      runtime.objects.captured_srv.Reset();
    }
    // No frame is traced until the helper has said that it reads them.
    for (uint32_t frame = 0; frame < 8 && !core::internal::InPieces(); ++frame) {
      present();
      core::Trace(context.Get(), nullptr, camera);
    }
    REQUIRE(core::internal::InPieces());
    leaf_frame({}, {{pair, NEAR_LEAF, BLENDED_LEAF, 2}});
    Bar("with the shared pieces: the layers have the draw", layers::LastDrawTaken() && scene.draws.size() == 1 && taken_whole(0, pair, 2, 0.5f));
    layers::EndScene();
    leaf_frame({}, {});
    Bar("and the main scene's next request has it not", shared.rt_capture_count == 0);
    core::internal::host.corner_pieces = false;
    layers::Install(false);
    bridge.rt_see_through = {};
  }
  target = false;
  cell = "pieces";
  const Object stood = object_of(5007.f, 33);
  const Object near_leaf = object_of(5008.f, 24);
  auto& pieces = bridge.pieces;
  {
    // As from the game's start: the buffer of the way without pieces is not there.
    const std::unique_lock lock(runtime.mutex);
    core::internal::host.corner_pieces = true;
    runtime.objects.captured.Reset();
    runtime.objects.captured_srv.Reset();
  }
  refuse(true);
  // No frame is traced until the helper has said that it reads them.
  for (uint32_t frame = 0; frame < 8 && !core::internal::InPieces(); ++frame) {
    present();
    core::Trace(context.Get(), nullptr, camera);
  }
  present();
  REQUIRE(core::internal::InPieces() && !material::surfaces.On());
  // The corners of the last request's captures, one capture behind the other, are those of `objects`.
  const auto streamed_own = [&](std::initializer_list<const Object*> objects) {
    std::vector<std::array<uint32_t, 4>> rows;
    for (const auto& capture : std::span(shared.rt_captures).first(shared.rt_capture_count)) {
      const auto corners = read_back(pieces.At(capture.first_vertex).buffer.Get(), capture.first_vertex & bridge_api::RT_PIECE_CORNER, capture.vertex_count);
      rows.insert(rows.end(), corners.begin(), corners.end());
    }
    size_t corners = 0;
    size_t own = 0;
    for (const Object* const object : objects) {
      for (uint32_t corner = 0; corner < object->corners; ++corner, ++corners) {
        const float x = (object->number * 100.f) + static_cast<float>(corner % 3 == 1);
        own += (corners < rows.size() && rows[corners][0] == std::bit_cast<uint32_t>(x)) ? 1u : 0u;
      }
    }
    std::printf("  %u captures with %zu corners in the pieces, %zu their own\n", shared.rt_capture_count, rows.size(), own);
    return own == corners && rows.size() == corners;
  };
  REQUIRE(draw(stood, 0, &wrapped) == 1);
  trace();
  const uint64_t stood_key = shared.rt_captures[0].key;
  REQUIRE(streamed_own({&stood}) && !held_of(stood_key).corners);
  refuse(false);
  present();
  REQUIRE(material::surfaces.On());
  REQUIRE(draw(unit, 2, nullptr) == 1 && draw(stood, 0, &wrapped) == 0);
  draw(last_unit, 2, nullptr);  // into the first one's capture or its own
  trace();
  Bar("a mesh that stands gets its own corners' values beside its draw", added_own(stood, stood_key) && held_of(stood_key).corners);
  Bar("the soldiers drawn before and behind it have their own corners", streamed_own({&unit, &last_unit}));
  come_back();
  {
    // As in a large battle: more corners than the way without pieces has room for.
    const std::unique_lock lock(runtime.mutex);
    runtime.captured_vertices = core::internal::MAX_VERTICES;
  }
  REQUIRE(draw(stood, 0, &wrapped) == 0);
  trace();
  Bar("also in a frame with more corners than the shared texture held", added_own(stood, stood_key));
  come_back();
  for (uint32_t place = pieces.Next(stood.corners); place != twattila::rt_pieces::NO_PLACE; place = pieces.Next(stood.corners)) {
    pieces.Take(pieces.At(place).corners - pieces.At(place).used);
  }
  REQUIRE(draw(stood, 0, &wrapped) == 0);
  trace();
  Bar("no piece has room for its positions: it stands in its place, no values are told", shared.rt_added_count == 0 && stands_bare(stood_key));
  present();
  REQUIRE(draw(stood, 0, &wrapped) == 0);
  trace();
  Bar("the next frame brings them", added_own(stood, stood_key));

  cell = "pieces_late";
  present();
  REQUIRE(draw(unit, 2, nullptr) == 1);
  trace();
  Bar("CONTROL: the soldier's corners at the frame's trace are its own", streamed_own({&unit}));
  draw_leaves({{near_leaf, NEAR_LEAF, BLENDED_LEAF}});
  Bar("a blended leaf drawn behind the trace leaves them to the frame's later requests", streamed_own({&unit}));
  leaf_frame({}, {});
  Bar("and is in no request, for there is no second set to hold it", shared.rt_capture_count == 0);
  }

  cell = "full";
  if (asked_cell.empty() || asked_cell == cell) {
    present();
    const std::unique_lock lock(runtime.mutex);
    auto& surfaces = material::surfaces;
    constexpr std::array<D3D11_TEXTURE_ADDRESS_MODE, 4> MODES = {D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_MIRROR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_BORDER};
    std::array<ComPtr<ID3D11SamplerState>, 16> samplers;
    for (size_t index = 0; index < samplers.size(); ++index) {
      const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = MODES[index % 4], .AddressV = MODES[index / 4], .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100.f};
      REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, &samplers[index])));
    }
    uint32_t most = 0;
    uint32_t last = 0;
    std::array<uint32_t, 16> materials = {};  // the first draw's with each pair of address modes
    for (uint32_t index = 0; index <= bridge_api::RT_MATERIALS; ++index) {
      static Look look;
      if (index % samplers.size() == 0) {
        look = look_of(D3D11_TEXTURE_ADDRESS_WRAP, index);
        surfaces.EndFrame();
      }
      context->PSSetShaderResources(0, 1, look.view.GetAddressOf());
      context->PSSetSamplers(0, 1, samplers[index % samplers.size()].GetAddressOf());
      const auto taken = surfaces.Take(context.Get(), KNOWN_WRITER, material::Layout::RIGID);
      REQUIRE(taken.number != 0);
      most = std::max(most, taken.material);
      last = taken.material;
      if (index < materials.size()) {
        materials[index] = taken.material;
      }
    }
    const auto records = surfaces.Request().materials;
    std::printf("  %zu records, the last draw's %u\n", records.size(), last);
    // As the helper's sampler heap has them: U's mode in the low two bits, D3D's number less one.
    bool own_modes = true;
    for (uint32_t index = 0; index < materials.size(); ++index) {
      const uint32_t pair = (static_cast<uint32_t>(MODES[index % 4]) - 1) | ((static_cast<uint32_t>(MODES[index / 4]) - 1) << 2);
      own_modes = own_modes && ((records[materials[index]].textures[MATERIAL_MAP_DIFFUSE] >> MATERIAL_ADDRESS_SHIFT) & (MATERIAL_SAMPLERS - 1)) == pair;
    }
    Bar("a material says its sampler's own modes, U's and V's", own_modes);
    Bar("the table is full", records.size() == bridge_api::RT_MATERIALS && most == bridge_api::RT_MATERIALS - 1);
    Bar("a draw after that has record 0: the floor in a hit's colour without textures", last == 0 && records[0].form == MATERIAL_KIND_FLOOR && records[0].textures[MATERIAL_MAP_DIFFUSE] == 0xFFFFu);
    context->ClearState();
  }

  end();
}
