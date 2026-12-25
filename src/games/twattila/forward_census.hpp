/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/path.hpp"
#include "../../utils/settings.hpp"
#include "../../utils/state.hpp"
#include "./anti_aliasing.hpp"
#include "./dlaa_bridge.hpp"
#include "./dxbc.hpp"
#include "./forward_census_rows.h"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./light_bounce.hpp"
#include "./object_motion.hpp"
#include "./rt_scene.hpp"
#include "./vertex_fetch.hpp"

// Forward Census (a button; G1 I0, d_g1_forward_shadow_1218.md section 6; information, it gates no code): the next
// frame's draws of the census's forward rows (FORWARD_ROWS: the sun-map readers, their shadowless twins, the never
// shadowed and the two unlit rows; the game's and the TDD mod's own) into tw_forward_census.txt next to the game's exe. Per draw: its shaders and row, its
// view (the main one or not) and its place against the trace, the occlusion and the tone mapper, its targets, blend,
// depth, stencil and raster state, its counts, whether its mesh and its instance (the mesh and its placement: SH-10) are
// among this frame's G-buffer scene draws or the game's shadow pass, and its samples against the main view's depth from
// four replays under occlusion queries on a copy of that depth (taken at the frame's first census draw in the main view;
// the draws on that depth), no target, no UAV, no stream output, no depth or stencil writes: its own depth test, always,
// in front of (LESS), on (EQUAL) it; behind = always - front - on.
// Once: shadowmap_PS's splits, fade and bounds at the first reader; the OIT lists' fragments a pixel (heads and nodes read
// back after every OIT batch: a pause), the share past K layers. Its events are registered at Install and only test a
// flag outside the census frame. The outcome (saved, or why not) goes to ReShade.log.
// I0a (d_gall_forward_rt_1218.md section 8, step I0a): the other forward passes' draws too (OTHER_FORWARD_ROWS); per draw the
// helper's requests and the add-on's steps (Ray Reconstruction's guides, the trace motion, the upscaler) done before it this
// frame, whether the fog pass drew before it, its blend class, the target slots the game leaves free (those the last draw's
// in-draw motion still holds marked), whether it wrote its own motion in the draw, dual-source factors and depth bias; once
// the steps' and the fog pass's places, the pixel shaders drawn both blending and not, the feature level and whether RGBA32F
// targets blend. A blending draw also says whether its mesh was drawn into a shadow map this frame or the last one (the
// frame before the census frame is watched for that alone; the mesh key below: another buffer or range of it shows "no").
// [OURS] The mesh key (the vertex buffer 0, the index buffer and the draw's range) and the instance key (with it the
// placement: the vertex shader's constant buffers b1-b4 with their first constants, its t0-t3, the instance streams and
// range): rt_core's scene key without the vertex shader's hash (a forward draw's shader is never the G-buffer's) and the
// cut-out mask. [OURS] The three D3D11 depth comparisons on the game's own draw: no shader of ours.
namespace twattila::forward_census {

namespace internal {

using Microsoft::WRL::ComPtr;

// [OURS] The census always ends: a query that never answers (a hung or removed GPU) would hold it, and the button,
// forever. 120 presents is past the deepest queue a driver may keep (IDXGIDevice1::SetMaximumFrameLatency: 3 by default,
// 16 at most), so every query the GPU ran has answered by then; the rest print "-".
constexpr uint32_t WAIT_PRESENTS = 120;
constexpr uint32_t HISTOGRAM = 33;  // fragments a pixel: 0..31, 32 and more (the counts past K use each list's length)
constexpr uint32_t EMPTY_HEAD = 0xFFFFFFFF;
constexpr uint32_t OVERFLOW_HEAD = 0xFFFFFFFE;  // 6FB93650: the pixel's list dropped past the node budget

// The forward pixel shaders outside FORWARD_ROWS: the 411 vanilla and 144 TDD rows of the other forward passes (skins,
// decals, particles, sky, effects) and the 8 lit particles, by hash (R-2228's census_rows.tsv, groups gall and lit_particle).
constexpr std::array<uint32_t, 563> OTHER_FORWARD_ROWS = {
    0x00B0264C, 0x00F6A0A7, 0x030648D7, 0x03616B82, 0x041974F5, 0x044359C8, 0x05F86DCB, 0x06043FCE, 0x07700A52,
    0x07D3A292, 0x07D4BF8A, 0x07DCA411, 0x08681AB2, 0x08B3885A, 0x0952BCA0, 0x097C0557, 0x0A134914, 0x0A9917C7,
    0x0B11EC57, 0x0BD43BB4, 0x0C1441BA, 0x0CB36840, 0x0EAAD6EB, 0x0EE51EC3, 0x0EF28FBA, 0x0F5FE5FF, 0x0F9A11BD,
    0x108BB86E, 0x11577AAB, 0x115E4CA6, 0x12081839, 0x12291E8C, 0x126C48AF, 0x132AE483, 0x134368E9, 0x1555A832,
    0x155DA311, 0x1578E1CF, 0x15EBF085, 0x16015C3B, 0x165C8D0D, 0x165F0059, 0x16F848E8, 0x170BDADB, 0x173C681F,
    0x177EE616, 0x18C16186, 0x196A92D5, 0x19966608, 0x1A68CBA4, 0x1B3A7764, 0x1BA31A7A, 0x1BC3224E, 0x1BD2532B,
    0x1CA34FCE, 0x1CB2682C, 0x1D7F778A, 0x1DD7A054, 0x1DD800B7, 0x1DE99A44, 0x1E121C2E, 0x1EB29E95, 0x1EB5F79B,
    0x1ECF7D99, 0x1F60E59D, 0x1F66CB5F, 0x1F916FD2, 0x1FF4782D, 0x20B4DA06, 0x20C25AA3, 0x20DA4F87, 0x219270C4,
    0x22FDEC9C, 0x236FB0F3, 0x2377EFD3, 0x23869AD2, 0x23DAD9F9, 0x2750679C, 0x27C78486, 0x27CF70CB, 0x28339CDC,
    0x28A19177, 0x28F948ED, 0x29096CBF, 0x29481EA3, 0x29CA89B7, 0x2A19B3DB, 0x2A655428, 0x2AB3876A, 0x2ACDCFEB,
    0x2C113505, 0x2C7476EB, 0x2C78FA33, 0x2CA01137, 0x2DF48E05, 0x2F1E755B, 0x2F43A731, 0x2F66954B, 0x3072A419,
    0x3155D539, 0x31D6610F, 0x320006F2, 0x32464E93, 0x324A1721, 0x329FFFF4, 0x32B98C9B, 0x330D72E3, 0x3369C65C,
    0x349A82A9, 0x3525122E, 0x35A07F25, 0x3603AAEC, 0x3682946E, 0x36BB9835, 0x36CBF676, 0x382BEFC1, 0x386B3250,
    0x38955C94, 0x38B98A52, 0x396E4FCC, 0x39C9AF55, 0x3A12A66D, 0x3A167B50, 0x3ACDBDC0, 0x3B8D9EB7, 0x3BAC2000,
    0x3C0832A6, 0x3C44E7A5, 0x3C8B1620, 0x3CAF8A45, 0x3CCD1397, 0x3D7997CB, 0x3DA5B62B, 0x3DF2C677, 0x3E979AE9,
    0x3E99D568, 0x3EADC611, 0x3EEA48FC, 0x3F61A2F1, 0x4023DBDD, 0x40942005, 0x40BEE5E9, 0x40BF520A, 0x40F816A2,
    0x414832E0, 0x4168FC97, 0x435ED9E9, 0x43EC76D7, 0x442988B6, 0x44413440, 0x44727F41, 0x44781507, 0x44E8FBAD,
    0x4594B92D, 0x46547955, 0x46DB8DAC, 0x471873B3, 0x471DE0DB, 0x47F464D3, 0x4871D714, 0x48CDC8D9, 0x48CE36CD,
    0x48D81D85, 0x4992C5CE, 0x49D51AB4, 0x4B19F2AD, 0x4BBC0406, 0x4C119158, 0x4C2971A4, 0x4D0C0E17, 0x4D7BA741,
    0x4D9407D2, 0x4E351A23, 0x4E6D3D9E, 0x4EEF7085, 0x4F8D848A, 0x50515C20, 0x506FCE18, 0x50CCBEF9, 0x5124E5FA,
    0x5174FAB1, 0x51D68D6F, 0x527791AB, 0x53461D2D, 0x53880CBC, 0x547A882F, 0x54B4DB94, 0x54FD75F1, 0x55465B1E,
    0x557E5AB3, 0x55F022C1, 0x563FBE6C, 0x56487B41, 0x575D416A, 0x58179462, 0x58471976, 0x58E00441, 0x58FCF41C,
    0x595096F0, 0x596838B6, 0x5977C8B8, 0x59C0452B, 0x5A8794B3, 0x5AB39716, 0x5B71BC1A, 0x5B9EF6B7, 0x5C4F2A54,
    0x5C6EFE56, 0x5ED8B416, 0x5F12FA84, 0x5F70DA34, 0x5FF49633, 0x60272FCB, 0x60B04DB8, 0x614CDDB9, 0x619A09E9,
    0x61D54DCC, 0x61EBA82F, 0x6398D121, 0x639E026D, 0x63ABC8C8, 0x63DC4408, 0x63F40745, 0x63F59B7F, 0x6401F897,
    0x642CE688, 0x646B03AB, 0x64DC3D21, 0x6515DF04, 0x659F6FAC, 0x65DC0B7E, 0x6621E075, 0x66932CB0, 0x6779AB5A,
    0x67991A54, 0x67F86BAC, 0x693D52D3, 0x69E42D67, 0x69F63DFA, 0x6A0CCC66, 0x6A212673, 0x6A3EE7DB, 0x6ADBC68F,
    0x6AEAA74A, 0x6B66A2D2, 0x6B86734B, 0x6C006550, 0x6C661E5D, 0x6C704B8B, 0x6C8F7E5E, 0x6CCB7E11, 0x6CE34848,
    0x6D895A43, 0x6D895D70, 0x6DA305B1, 0x6DCB7332, 0x6DCB7DA0, 0x6DFC4F31, 0x6E231187, 0x6E54C218, 0x6E593D1A,
    0x6E64205F, 0x6EA2DD80, 0x6F3CD6BE, 0x6FB7F890, 0x70253112, 0x7063B137, 0x70924DCC, 0x70BCECD0, 0x70E39880,
    0x71D487DD, 0x72725CB9, 0x72CD372C, 0x7335080B, 0x740CFCD0, 0x75591EE5, 0x759B2DCA, 0x75F92D2B, 0x7678C4E7,
    0x76CC04F6, 0x76F07A50, 0x7727B9B0, 0x77BC327B, 0x77D58A8A, 0x78353FCE, 0x7857116E, 0x78AE5DCD, 0x7942F662,
    0x79A71E7B, 0x79CFC4DA, 0x7B9152CD, 0x7C9A2ECC, 0x7CC57429, 0x7DB583A8, 0x7E01AC21, 0x7E600FA0, 0x7E86217B,
    0x7EBCAFF6, 0x7F93B452, 0x7FC75DDD, 0x8005CDCB, 0x8068B1D5, 0x8090DB3F, 0x8159926F, 0x81A9794C, 0x82065316,
    0x8264971A, 0x82DB0019, 0x8326562F, 0x83AC8CC7, 0x842E8961, 0x84823EF4, 0x8633E3B9, 0x8644CAA0, 0x866DF6AB,
    0x87F34D6D, 0x88FB4A08, 0x897B04AF, 0x8A35B929, 0x8A4077FE, 0x8B2324FC, 0x8BB5E5D4, 0x8C6FB9E2, 0x8C95C43E,
    0x8CFE05F1, 0x8E5C9F91, 0x8EA49AD4, 0x900BC4F4, 0x9013700A, 0x901FA930, 0x905429B6, 0x91B7A08A, 0x92511344,
    0x9298A264, 0x92DBA000, 0x930E90C0, 0x945553FE, 0x94CAAC64, 0x94D25B77, 0x9566DB96, 0x9665468A, 0x96FA7D8D,
    0x9727A75D, 0x976EFD11, 0x97C16F16, 0x97D37B16, 0x9865F627, 0x98B71765, 0x994C6170, 0x9995395F, 0x9A630C66,
    0x9B50C254, 0x9BE390E6, 0x9BEB40B2, 0x9C96DEF7, 0x9D20CE2E, 0x9F0F152F, 0x9F1FDBD6, 0x9FCD16AA, 0x9FEE0B31,
    0xA068543A, 0xA08FF3C6, 0xA0F08261, 0xA11789CD, 0xA12185D9, 0xA1CC12FA, 0xA2C83D3D, 0xA5BF6893, 0xA5ED3364,
    0xA602E6F8, 0xA698261D, 0xA6CC6D1C, 0xA6F7A918, 0xA933602F, 0xAB853405, 0xAC1B72C8, 0xAC4F3EC6, 0xAC9C298C,
    0xACE33D5D, 0xAD5DE2C3, 0xAD6E3648, 0xAD9BBBB4, 0xAE3909C8, 0xAE752FFE, 0xAEAF5851, 0xB02E1DF6, 0xB118F4ED,
    0xB1204CBC, 0xB1383E92, 0xB24AC247, 0xB2C8DB18, 0xB36003A2, 0xB36AFA93, 0xB36E618D, 0xB3CDDA5F, 0xB488888A,
    0xB626B899, 0xB685FDB8, 0xB6A57DB6, 0xB6AF6888, 0xB7F72E2D, 0xB811FE28, 0xB8C61461, 0xB947787A, 0xB987D262,
    0xB9B8931C, 0xBA1D2E60, 0xBBF672F7, 0xBC702446, 0xBD1FC9B6, 0xBDC845C5, 0xBE20A320, 0xBEA91318, 0xBEAAAF87,
    0xBEC6E3EE, 0xBECC9DF0, 0xBEFF28E2, 0xBF7A5202, 0xBFB25FDD, 0xBFF27E93, 0xC00FEDBB, 0xC0237E70, 0xC0390DD0,
    0xC0B1FFF2, 0xC1184232, 0xC1FBC8F0, 0xC31EB2F8, 0xC37715D0, 0xC44645E7, 0xC46D0250, 0xC49F0B81, 0xC4B9E4CA,
    0xC4C388AC, 0xC51C2603, 0xC58ADF66, 0xC80E6A39, 0xC89EBC29, 0xC8C04203, 0xCAA2AD69, 0xCB3748EB, 0xCB84AF2C,
    0xCBEC1731, 0xCCA38E54, 0xCCA5C578, 0xCCDAC449, 0xCD4033D3, 0xCD603404, 0xCD676E16, 0xCD78DC27, 0xCD975C19,
    0xCDA4757C, 0xCDDD444B, 0xCED78BB5, 0xD0A5BF42, 0xD0AB05B0, 0xD18CECD8, 0xD1CD3F22, 0xD241414B, 0xD29DCED8,
    0xD3371612, 0xD34B10EA, 0xD36C6D0F, 0xD45D1441, 0xD53747BB, 0xD6202857, 0xD65BF0BE, 0xD6662874, 0xD672D7D0,
    0xD678885F, 0xD6920602, 0xD714BF3D, 0xD74889A2, 0xD75F0D4F, 0xD764361C, 0xD76B8A24, 0xD7D3FE43, 0xD876E31E,
    0xD93EB549, 0xD95DD86C, 0xD993F70E, 0xD9C669D0, 0xDACAB000, 0xDAE0CBD9, 0xDBA2D084, 0xDBDD2304, 0xDBDF97DD,
    0xDBE508A2, 0xDC1F39FD, 0xDC50532B, 0xDC9602DA, 0xDCE638E4, 0xDCF264B9, 0xDD0C9A37, 0xDD0F2C71, 0xDD3DE1C5,
    0xDD4FDA96, 0xDD5A35A0, 0xDD603594, 0xDDCFC803, 0xDE99991C, 0xDF0F041A, 0xDF2D761B, 0xDF7699C3, 0xDF98CBDF,
    0xE0C9CA40, 0xE0D1499D, 0xE0D8E0FD, 0xE137771F, 0xE1B17ABB, 0xE37D318C, 0xE3CFB4F9, 0xE3E00713, 0xE3EA29FC,
    0xE5F1AA0D, 0xE7543734, 0xE75EF048, 0xE7991FFC, 0xE7D38C7A, 0xE7FC6382, 0xE8464057, 0xE84D0FC4, 0xE8B6A195,
    0xE93EDB4C, 0xEA536F26, 0xEA5AB372, 0xEA6CC1FE, 0xEB0D75C1, 0xEBAF036F, 0xEC07B5BD, 0xEC272DCC, 0xEC7E4FBC,
    0xEC9A430E, 0xED832C82, 0xEE286391, 0xEEA7A72D, 0xEF782349, 0xEFABAC3A, 0xF0363A5E, 0xF1839AB9, 0xF1F790D3,
    0xF293073D, 0xF3966063, 0xF4017FD2, 0xF43332C7, 0xF4A23903, 0xF4D501C4, 0xF5379F78, 0xF5F72EFF, 0xF5F73B79,
    0xF731B975, 0xF7946318, 0xF8EF474B, 0xF9D9D3FB, 0xFA28B9D5, 0xFA440430, 0xFAC4B4A5, 0xFC108820, 0xFC44FB0D,
    0xFC997C39, 0xFDEFF126, 0xFEAD0DA2, 0xFF04DE2A, 0xFF4FCC3C,
};
// The game's battle fog pass: its MSAA (ps_4_1) and its ps_3_0 build.
constexpr std::array<uint32_t, 2> FOG_PASSES = {0xA538288B, 0xA6A0F887};

// A frame's steps between its draws: the helper's requests (dlaa_bridge::RequestKind), then the add-on's own.
enum Step : size_t { SUN_OCCLUSION = dlaa_bridge::REQUEST_KINDS, GUIDES, TRACE_MOTION, UPSCALED, STEPS };
constexpr std::array<std::string_view, STEPS> STEP_NAMES = {"evaluate", "scene", "bounce", "reflections", "di", "late", "present",
                                                            "sizes", "sun occlusion", "guides", "trace motion", "upscaled"};
constexpr uint32_t REQUESTS = (1u << dlaa_bridge::REQUEST_KINDS) - 1;

enum class Phase : uint8_t { IDLE, REQUESTED, BEFORE, CENSUS, READING };
// The replays: the draw's own depth test, ALWAYS, LESS (in front of the frame's depth), EQUAL (on it).
enum Test : uint8_t { OWN, ALWAYS, FRONT, ON, TESTS };

struct Draw {
  uint32_t index = 0;
  uint32_t pixel_shader = 0;
  uint32_t vertex_shader = 0;
  const ForwardRow* row = nullptr;  // nullptr: one of OTHER_FORWARD_ROWS
  bool main_view = false;
  bool after_trace = false;
  bool after_occlusion = false;
  bool after_tonemap = false;
  bool after_fog = false;
  uint32_t steps = 0;  // the frame's steps before it, a bit a Step
  bool motion_in_draw = false;
  std::string kind;  // draw, indexed, indirect
  uint32_t count = 0;
  uint32_t instances = 0;
  std::string targets;
  std::string state;
  std::string free_targets;
  std::string blend_class;
  bool blends = false;
  bool writes_depth = false;
  uint64_t mesh = 0;
  uint64_t instance = 0;
  bool replayed = false;
  std::array<ComPtr<ID3D11Query>, TESTS> queries;
};

struct Keys {
  std::unordered_set<uint64_t> meshes;
  std::unordered_set<uint64_t> instances;
  uint32_t draws = 0;
  std::string target;  // its depth target's size and format
};

// A frame's depth-only draws into shadow maps, any vertex shader's.
struct Casters {
  std::unordered_set<uint64_t> meshes;
  uint32_t draws = 0;
};

struct State {
  std::shared_mutex mutex;
  std::atomic_bool in_frame = false;
  Phase phase = Phase::IDLE;
  ComPtr<ID3D11Device> device;
  std::span<const light_bounce::SunDraw> suns;
  uint32_t draws = 0;
  uint32_t first_after_trace = UINT32_MAX;
  uint32_t first_after_tonemap = UINT32_MAX;
  uint64_t bridge_value = 0;  // the bridge's at the last look
  uint32_t seen = 0;          // the steps this frame's own frame numbers said done at the last look
  uint32_t done = 0;          // the steps named so far
  std::vector<std::string> steps;
  std::vector<std::string> fog;
  std::vector<Draw> census;
  Keys gbuffer;  // scene shaders' draws with a colour target, before the trace
  Casters casters_before;
  Casters casters;
  uint32_t foliage_gbuffer = 0;
  uint32_t grass_gbuffer = 0;
  std::unordered_map<uintptr_t, Keys> depth_only;  // scene shaders' draws with no colour target, by depth target
  std::map<uint32_t, uint32_t> other_readers;      // pixel shaders reading a sun atlas, neither a row nor a sun draw
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  uintptr_t depth_source = 0;
  std::string depth_note = "no census draw had a depth target";
  std::string shadow_constants = "no reader drew";
  uintptr_t atlas = 0;
  ComPtr<ID3D11UnorderedAccessView> oit_heads;
  ComPtr<ID3D11UnorderedAccessView> oit_nodes;
  std::vector<std::string> oit;
  uint32_t presents_waited = 0;
};
static State state;

inline std::string Describe(ID3D11Resource* resource) {
  if (ComPtr<ID3D11Texture2D> texture; resource != nullptr && SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    return std::format("{}x{}{}{} f{}", desc.Width, desc.Height, desc.ArraySize > 1 ? std::format("[{}]", desc.ArraySize) : "",
                       desc.SampleDesc.Count > 1 ? std::format(" x{}", desc.SampleDesc.Count) : "", static_cast<int>(desc.Format));
  }
  return (resource != nullptr) ? "buffer" : "-";
}

template <typename View>
ComPtr<ID3D11Resource> ResourceOf(View* view) {
  ComPtr<ID3D11Resource> resource;
  if (view != nullptr) {
    view->GetResource(resource.GetAddressOf());
  }
  return resource;
}

// One OIT batch's lists read back (a pause: it waits for the GPU) into a line: the heads' values, the fragments a pixel,
// the share of fragments past K layers. Each list is walked to its end, each node stamped with its list's head: a node
// is in one list alone (its fragment's), so a list that comes back to its own node has a cycle and one that reaches
// another list's node shares its tail (stale heads; both counted apart, not in the fragments). Every node is walked once.
inline std::string ReadLists(ID3D11DeviceContext* context) {
  ComPtr<ID3D11Buffer> heads_buffer;
  ComPtr<ID3D11Buffer> nodes_buffer;
  if (ComPtr<ID3D11Resource> resource = ResourceOf(state.oit_heads.Get()); resource) {
    resource.As(&heads_buffer);
  }
  if (ComPtr<ID3D11Resource> resource = ResourceOf(state.oit_nodes.Get()); resource) {
    resource.As(&nodes_buffer);
  }
  if (!heads_buffer || !nodes_buffer) return "its lists are no buffers";
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const D3D11_BUFFER_DESC count_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> count;
  if (FAILED(device->CreateBuffer(&count_desc, nullptr, count.GetAddressOf()))) return "no staging buffer";
  context->CopyStructureCount(count.Get(), 0, state.oit_nodes.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(count.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return "its node count not read";
  const uint32_t allocated = *static_cast<const uint32_t*>(mapped.pData);
  context->Unmap(count.Get(), 0);
  D3D11_BUFFER_DESC heads_desc = {};
  D3D11_BUFFER_DESC nodes_desc = {};
  heads_buffer->GetDesc(&heads_desc);
  nodes_buffer->GetDesc(&nodes_desc);
  const uint32_t capacity = nodes_desc.ByteWidth / 12;
  const uint32_t nodes_kept = std::min(allocated, capacity);
  const auto heads = frame_trace::ReadBuffer<uint32_t>(context, heads_buffer.Get(), 0, heads_desc.ByteWidth / 4);
  const auto nodes = frame_trace::ReadBuffer<uint32_t>(context, nodes_buffer.Get(), 0, nodes_kept * 3);
  if (heads.empty() || (nodes_kept != 0 && nodes.empty())) return std::format("{} nodes allocated, the lists not read", allocated);
  std::array<uint64_t, HISTOGRAM> pixels = {};
  std::array<uint64_t, 17> past = {};  // fragments past K layers, K = 0..16
  uint64_t empty = 0;
  uint64_t dropped = 0;
  uint64_t other = 0;
  uint64_t cyclic = 0;
  uint64_t shared = 0;
  uint64_t fragments = 0;
  std::vector<uint32_t> owner(nodes_kept, UINT32_MAX);  // the head (its index) whose list walked the node
  for (uint32_t pixel = 0; pixel < heads.size(); ++pixel) {
    const uint32_t head = heads[pixel];
    if (head == EMPTY_HEAD) {
      ++empty;
      continue;
    }
    if (head == OVERFLOW_HEAD) {
      ++dropped;
      continue;
    }
    if (head >= nodes_kept) {
      ++other;
      continue;
    }
    uint32_t length = 0;
    uint32_t node = head;
    while (node < nodes_kept && owner[node] == UINT32_MAX) {
      owner[node] = pixel;
      ++length;
      node = nodes[(size_t{node} * 3) + 2];
    }
    if (node < nodes_kept) {
      if (owner[node] == pixel) {
        ++cyclic;
      } else {
        ++shared;
      }
      continue;
    }
    ++pixels[std::min(length, HISTOGRAM - 1)];
    fragments += length;
    for (uint32_t layers = 0; layers < past.size(); ++layers) past[layers] += (length > layers) ? length - layers : 0;
  }
  std::string text = std::format(
      "{} heads ({} empty, {} dropped past the budget, {} other values, {} lists with a cycle, {} sharing another's tail), {} of {} nodes allocated, "
      "{} fragments in lists;",
      heads.size(), empty, dropped, other, cyclic, shared, allocated, capacity, fragments);
  text += " pixels by fragments:";
  for (uint32_t length = 1; length < HISTOGRAM; ++length) {
    if (pixels[length] != 0) {
      text += std::format(" {}{}:{}", length, length == HISTOGRAM - 1 ? "+" : "", pixels[length]);
    }
  }
  text += "; share past K:";
  uint32_t smallest = UINT32_MAX;
  for (uint32_t layers = 1; layers < past.size(); ++layers) {
    const double share = (fragments != 0) ? static_cast<double>(past[layers]) / static_cast<double>(fragments) : 0.0;
    text += std::format(" {}:{:.4f}", layers, share);
    if (smallest == UINT32_MAX && share <= 0.01) {
      smallest = layers;
    }
  }
  return text + (smallest == UINT32_MAX ? "; no K up to 16 leaves 1 % or less" : std::format("; smallest K at 1 % or less: {}", smallest));
}

inline std::string StepNames(uint32_t steps) {
  std::string text;
  for (size_t step = 0; step < STEPS; ++step) {
    if ((steps & (1u << step)) != 0) {
      text += std::format("{}{}", text.empty() ? "" : ", ", STEP_NAMES[step]);
    }
  }
  return text;
}

// The steps since the last look. The add-on's by the frame number each leaves; the helper's requests counted by the bridge's
// value (odd at a request, even once answered: two a request), the last named by what it wrote for the helper, those before it
// by their results' frame numbers. No clock: GetTickCount64 stands still for up to 16 ms.
inline void NoteSteps(std::string_view place) {
  uint32_t now = 0;
  const auto note = [&now](size_t step, bool done) { now |= done ? (1u << step) : 0u; };
  {
    auto& runtime = rt_scene::internal::runtime;
    const std::shared_lock lock(runtime.mutex);
    note(dlaa_bridge::TRACE_SCENE, runtime.traced_frame == runtime.frame);
    note(dlaa_bridge::TRACE_BOUNCE, runtime.bounced_frame == runtime.frame);
    note(dlaa_bridge::TRACE_REFLECTIONS, runtime.reflected_frame == runtime.frame);
    note(SUN_OCCLUSION, runtime.occlusion_frame == runtime.frame);
  }
  {
    auto& runtime = anti_aliasing::internal::runtime;
    const std::shared_lock lock(runtime.mutex);
    note(GUIDES, runtime.objects.guides_frame == runtime.frame);
    note(TRACE_MOTION, runtime.objects.trace_motion_frame == runtime.frame);
    note(UPSCALED, runtime.upscaled_frame == runtime.frame);
    note(dlaa_bridge::EVALUATE, runtime.upscaled_frame == runtime.frame);
  }
  const uint32_t fresh = now & ~std::exchange(state.seen, state.seen | now);
  const auto& bridge = dlaa_bridge::bridge;
  const uint64_t before = std::exchange(state.bridge_value, bridge.value);
  const uint64_t count = ((bridge.value + 1) / 2) - (bridge.value >= before ? (before + 1) / 2 : 0);
  uint32_t asked = 0;
  if (count != 0 && bridge.shared != nullptr) {
    size_t last = dlaa_bridge::EVALUATE;
    if (bridge.shared->fg_request != 0) {
      last = dlaa_bridge::PRESENT_FRAME;
    } else if (bridge.shared->rt_request != 0) {
      last = bridge.shared->rt_request;  // 1 to 5: TRACE_SCENE to TRACE_LATE
    } else if (bridge.shared->render_sizes_request != 0) {
      last = dlaa_bridge::ASK_RENDER_SIZES;
    }
    asked = 1u << last;
    const uint32_t earlier = fresh & REQUESTS & ~asked;
    if (static_cast<uint64_t>(std::popcount(earlier)) < count) {
      asked |= earlier;
    }
  }
  const uint32_t steps = asked | (fresh & ~REQUESTS);
  const uint64_t unnamed = count - static_cast<uint64_t>(std::popcount(asked));
  if (steps == 0 && unnamed == 0) return;
  state.done |= steps;
  state.steps.push_back(std::format("{}: {}{}", place, StepNames(steps), unnamed != 0 ? std::format(" + {} not named", unnamed) : ""));
}

// The last draw's motion written by the draw itself: its targets are still bound at the next look (a bind of the game's
// between hides them).
inline void NoteMotionInDraw() {
  if (!state.census.empty() && state.census.back().index + 1 == state.draws) {
    state.census.back().motion_in_draw = object_motion::internal::targets_kept.load(std::memory_order_relaxed);
  }
}

// The design's blend classes (section 4.5, S4): what the draw's colour does to the colour behind it.
constexpr std::string_view BlendClass(const D3D11_RENDER_TARGET_BLEND_DESC& target) {
  if (target.BlendEnable == FALSE) return "opaque";
  if (target.BlendOp != D3D11_BLEND_OP_ADD) return "other";
  switch (target.DestBlend) {
    case D3D11_BLEND_INV_SRC_ALPHA:
      if (target.SrcBlend == D3D11_BLEND_SRC_ALPHA) return "alpha";
      return (target.SrcBlend == D3D11_BLEND_ONE) ? "premultiplied" : "other";
    case D3D11_BLEND_ONE:
      return (target.SrcBlend == D3D11_BLEND_ONE || target.SrcBlend == D3D11_BLEND_SRC_ALPHA) ? "additive" : "other";
    case D3D11_BLEND_ZERO:
      if (target.SrcBlend == D3D11_BLEND_ONE) return "replace";
      return (target.SrcBlend == D3D11_BLEND_DEST_COLOR) ? "multiply" : "other";
    case D3D11_BLEND_SRC_COLOR:
      return (target.SrcBlend == D3D11_BLEND_ZERO || target.SrcBlend == D3D11_BLEND_DEST_COLOR) ? "multiply" : "other";
    default:
      return "other";
  }
}

// The frame's draws: the census rows' kept (state, keys, replays), the scene shaders' keyed, the other atlas readers counted.
inline void OnAnyDraw(reshade::api::command_list* cmd_list, const char* kind, uint32_t count, uint32_t instances, uint32_t first, int32_t base,
                      uint32_t first_instance, reshade::api::resource indirect_buffer, uint64_t indirect_offset) {
  if (!state.in_frame.load(std::memory_order_relaxed)) return;
  ID3D11DeviceContext* native = rt_scene::internal::NativeContext(cmd_list);
  if (native == nullptr) return;
  const std::lock_guard lock(state.mutex);
  if (state.phase != Phase::BEFORE && state.phase != Phase::CENSUS) return;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> colours = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> uavs = {};
  ID3D11DepthStencilView* depth_target = nullptr;
  native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(colours.size()), colours.data(), &depth_target, 0,
                                                    static_cast<UINT>(uavs.size()), uavs.data());
  // Owned here (the Gets added references).
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> colour_refs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_PS_CS_UAV_REGISTER_COUNT> uav_refs;
  for (size_t slot = 0; slot < colours.size(); ++slot) colour_refs[slot].Attach(colours[slot]);
  for (size_t slot = 0; slot < uavs.size(); ++slot) uav_refs[slot].Attach(uavs[slot]);
  ComPtr<ID3D11DepthStencilView> depth_ref;
  depth_ref.Attach(depth_target);
  const ComPtr<ID3D11Resource> depth_resource = ResourceOf(depth_target);
  // The mesh (vertex buffer 0, the index buffer, the draw's range) and the instance (with it the placement: b1-b4 and
  // their first constants, t0-t3, the other vertex buffers, the instance range).
  const auto keys = [&] {
    uint64_t key = 14695981039346656037ull;
    const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
    std::array<ID3D11Buffer*, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> buffers = {};
    std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> strides = {};
    std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> offsets = {};
    native->IAGetVertexBuffers(0, 4, buffers.data(), strides.data(), offsets.data());
    ComPtr<ID3D11Buffer> index_buffer;
    DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
    UINT index_offset = 0;
    native->IAGetIndexBuffer(index_buffer.GetAddressOf(), &index_format, &index_offset);
    const vertex_fetch::Bound game_indices = vertex_fetch::GameIndexBuffer({.buffer = index_buffer.Get(), .format = index_format, .offset = index_offset});
    mix(reinterpret_cast<uintptr_t>(buffers[0]));
    mix((uint64_t{strides[0]} << 32) | offsets[0]);
    mix(reinterpret_cast<uintptr_t>(game_indices.buffer));
    mix((uint64_t{static_cast<uint32_t>(game_indices.format)} << 32) | game_indices.offset);
    for (const uint64_t value : {uint64_t{count}, uint64_t{first}, uint64_t{static_cast<uint32_t>(base)}}) mix(value);
    const uint64_t mesh = key;
    for (UINT slot = 1; slot < 4; ++slot) {
      mix(reinterpret_cast<uintptr_t>(buffers[slot]));
      mix((uint64_t{strides[slot]} << 32) | offsets[slot]);
    }
    for (auto* buffer : buffers) {
      if (buffer != nullptr) {
        buffer->Release();
      }
    }
    mix(instances);
    mix(first_instance);
    std::array<ID3D11Buffer*, 4> constants = {};
    std::array<UINT, 4> first_constants = {};
    std::array<UINT, 4> constant_counts = {};
    if (ComPtr<ID3D11DeviceContext1> context1; SUCCEEDED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
      context1->VSGetConstantBuffers1(1, 4, constants.data(), first_constants.data(), constant_counts.data());
    } else {
      native->VSGetConstantBuffers(1, 4, constants.data());
    }
    std::array<ID3D11ShaderResourceView*, 4> textures = {};
    native->VSGetShaderResources(0, 4, textures.data());
    for (size_t slot = 0; slot < constants.size(); ++slot) {
      mix(reinterpret_cast<uintptr_t>(constants[slot]));
      mix(first_constants[slot]);
      if (constants[slot] != nullptr) {
        constants[slot]->Release();
      }
    }
    for (auto* texture : textures) {
      mix(reinterpret_cast<uintptr_t>(texture));
      if (texture != nullptr) {
        texture->Release();
      }
    }
    return std::pair<uint64_t, uint64_t>{mesh, key};
  };
  // A sun atlas as the sun draws find theirs (rt_scene's OnSunDraw): a square depth texture, 1024 and up.
  const auto shadow_map = [](const ComPtr<ID3D11Resource>& resource) {
    D3D11_TEXTURE2D_DESC desc = {};
    if (ComPtr<ID3D11Texture2D> texture; resource && SUCCEEDED(resource.As(&texture))) {
      texture->GetDesc(&desc);
    }
    return desc.Width == desc.Height && desc.Width >= 1024
           && (desc.Format == DXGI_FORMAT_R32_TYPELESS || desc.Format == DXGI_FORMAT_R24G8_TYPELESS || desc.Format == DXGI_FORMAT_R16_TYPELESS);
  };
  if (shadow_map(depth_resource) && std::ranges::none_of(colours, [](const auto* view) { return view != nullptr; })) {
    auto& casters = (state.phase == Phase::BEFORE) ? state.casters_before : state.casters;
    casters.meshes.insert(keys().first);
    ++casters.draws;
  }
  if (state.phase == Phase::BEFORE) return;
  NoteSteps(std::format("before draw {}", state.draws));
  NoteMotionInDraw();
  const uint32_t index = state.draws++;
  const bool after_trace = (state.seen & (1u << dlaa_bridge::TRACE_SCENE)) != 0;
  const bool after_occlusion = (state.seen & (1u << SUN_OCCLUSION)) != 0;
  const bool after_tonemap = frame_history::tonemapped.load(std::memory_order_relaxed);
  if (after_trace && state.first_after_trace == UINT32_MAX) {
    state.first_after_trace = index;
  }
  if (after_tonemap && state.first_after_tonemap == UINT32_MAX) {
    state.first_after_tonemap = index;
  }
  const uint32_t pixel_shader = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::pixel_shader);
  const uint32_t vertex_shader = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::vertex_shader);
  const auto found = std::ranges::lower_bound(FORWARD_ROWS, pixel_shader, {}, &ForwardRow::hash);
  const ForwardRow* row = (found != FORWARD_ROWS.end() && found->hash == pixel_shader) ? &*found : nullptr;
  if (std::ranges::find(FOG_PASSES, pixel_shader) != FOG_PASSES.end()) {
    state.fog.push_back(std::format("draw {} (ps {:08X})", index, pixel_shader));
  }
  if (row == nullptr) {
    // An OIT batch ends at the first other draw after it: its lists read (every batch: Bar K reads the frame's last).
    if (state.oit_nodes) {
      state.oit.push_back(std::format("before draw {}: {}", index, ReadLists(native)));
    }
    state.oit_heads.Reset();
    state.oit_nodes.Reset();
  }
  if (row == nullptr && !std::ranges::binary_search(OTHER_FORWARD_ROWS, pixel_shader)) {
    const auto scene = std::ranges::find(rt_scene::internal::scene_shaders, vertex_shader, &rt_scene::SceneShader::hash);
    if (scene != rt_scene::internal::scene_shaders.end()) {
      const auto [mesh, instance] = keys();
      Keys* kept = nullptr;
      if (colours[0] != nullptr && !after_trace) {
        kept = &state.gbuffer;
        state.foliage_gbuffer += scene->foliage ? 1 : 0;
        state.grass_gbuffer += scene->grass ? 1 : 0;
      } else if (colours[0] == nullptr && depth_resource) {
        kept = &state.depth_only[reinterpret_cast<uintptr_t>(depth_resource.Get())];
        if (kept->target.empty()) {
          kept->target = Describe(depth_resource.Get());
        }
      }
      if (kept != nullptr) {
        kept->meshes.insert(mesh);
        kept->instances.insert(instance);
        ++kept->draws;
      }
    }
    if (std::ranges::none_of(state.suns, [&](const light_bounce::SunDraw& sun) { return sun.shader_hash == pixel_shader; })) {
      std::array<ID3D11ShaderResourceView*, 16> views = {};
      native->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      bool reads_atlas = false;
      for (auto* view : views) {
        if (view == nullptr) continue;
        reads_atlas = reads_atlas || shadow_map(ResourceOf(view));
        view->Release();
      }
      if (reads_atlas) {
        ++state.other_readers[pixel_shader];
      }
    }
    return;
  }
  Draw draw = {.index = index, .pixel_shader = pixel_shader, .vertex_shader = vertex_shader, .row = row,
               .main_view = frame_history::MainViewport(native), .after_trace = after_trace, .after_occlusion = after_occlusion,
               .after_tonemap = after_tonemap, .after_fog = !state.fog.empty(), .steps = state.done, .kind = kind, .count = count, .instances = instances};
  std::tie(draw.mesh, draw.instance) = keys();
  // Targets: viewport, colour targets, depth, UAVs.
  D3D11_VIEWPORT viewport = {};
  UINT viewports = 1;
  native->RSGetViewports(&viewports, &viewport);
  draw.targets = std::format("vp {}x{} at {},{}", viewport.Width, viewport.Height, viewport.TopLeftX, viewport.TopLeftY);
  UINT colour_count = 0;
  // The add-on's own targets (object_motion.hpp DRAWN_SLOTS), left bound by the last draw that wrote them: the game leaves these slots free.
  const auto drawn_name = [&](size_t slot) -> std::string_view {
    if (slot < object_motion::internal::DRAWN_SLOTS.front()
        || !object_motion::internal::DrawnTargetView(reinterpret_cast<uint64_t>(colours[slot]), static_cast<uint32_t>(slot))) {
      return {};
    }
    return slot == dxbc::FACE_TARGET ? " (normal)" : " (motion)";
  };
  for (size_t slot = 0; slot < colours.size(); ++slot) {
    if (!drawn_name(slot).empty() || (colours[slot] == nullptr && uavs[slot] == nullptr)) {
      draw.free_targets += std::format("{}{}{}", draw.free_targets.empty() ? "" : ",", slot, drawn_name(slot));
    }
    if (colours[slot] == nullptr) continue;
    D3D11_RENDER_TARGET_VIEW_DESC desc = {};
    colours[slot]->GetDesc(&desc);
    draw.targets += std::format(" rt{} {} v{}{}", slot, Describe(ResourceOf(colours[slot]).Get()), static_cast<int>(desc.Format), drawn_name(slot));
    colour_count = static_cast<UINT>(slot) + 1;
  }
  draw.targets += std::format(" ds {}", Describe(depth_resource.Get()));
  bool read_only_depth = false;
  if (depth_target != nullptr) {
    D3D11_DEPTH_STENCIL_VIEW_DESC desc = {};
    depth_target->GetDesc(&desc);
    read_only_depth = (desc.Flags & D3D11_DSV_READ_ONLY_DEPTH) != 0;
    draw.targets += std::format(" v{}{}", static_cast<int>(desc.Format), read_only_depth ? " read-only" : "");
  }
  for (size_t slot = colour_count; slot < uavs.size(); ++slot) {
    if (uavs[slot] == nullptr) continue;
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
    uavs[slot]->GetDesc(&desc);
    draw.targets += std::format(" u{} {}{}", slot, Describe(ResourceOf(uavs[slot]).Get()),
                                desc.ViewDimension == D3D11_UAV_DIMENSION_BUFFER ? std::format(" flags {}", desc.Buffer.Flags) : "");
    // The OIT lists (6FB93650): heads a raw buffer, nodes a structured one with its counter.
    if (row != nullptr && row->family == ForwardFamily::OIT_FOLIAGE && desc.ViewDimension == D3D11_UAV_DIMENSION_BUFFER) {
      if ((desc.Buffer.Flags & D3D11_BUFFER_UAV_FLAG_RAW) != 0) {
        state.oit_heads = uavs[slot];
      }
      if ((desc.Buffer.Flags & D3D11_BUFFER_UAV_FLAG_COUNTER) != 0) {
        state.oit_nodes = uavs[slot];
      }
    }
  }
  // Blend (target 0), depth, stencil, raster.
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), factor.data(), &sample_mask);
  D3D11_BLEND_DESC blend_desc = {.RenderTarget = {{.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
  if (blend) {
    blend->GetDesc(&blend_desc);
  }
  const auto& target0 = blend_desc.RenderTarget[0];
  draw.state = std::format("blend {} {}/{}/{} a {}/{}/{} mask {:X} a2c {} factor {} {} {} {}", target0.BlendEnable != FALSE, static_cast<int>(target0.SrcBlend),
                           static_cast<int>(target0.DestBlend), static_cast<int>(target0.BlendOp), static_cast<int>(target0.SrcBlendAlpha),
                           static_cast<int>(target0.DestBlendAlpha), static_cast<int>(target0.BlendOpAlpha), target0.RenderTargetWriteMask,
                           blend_desc.AlphaToCoverageEnable != FALSE, factor[0], factor[1], factor[2], factor[3]);
  // The first target's own blend, then every other bound target's (independent blending alone gives them their own).
  const auto first_colour = static_cast<size_t>(std::ranges::find_if(colours, [](const auto* view) { return view != nullptr; }) - colours.begin());
  for (size_t slot = first_colour; slot < colour_count; ++slot) {
    if (colours[slot] == nullptr || !drawn_name(slot).empty()) continue;
    const auto& target = blend_desc.RenderTarget[blend_desc.IndependentBlendEnable != FALSE ? slot : 0];
    draw.blends = draw.blends || target.BlendEnable != FALSE;
    const std::string_view blend_class = BlendClass(target);
    if (slot == first_colour) {
      draw.blend_class = blend_class;
    } else if (draw.blend_class != blend_class) {
      draw.blend_class += std::format(" rt{} {}", slot, blend_class);
    }
    if (slot != 0 && blend_desc.IndependentBlendEnable != FALSE) {
      draw.state += std::format(" rt{} {} {}/{}/{} a {}/{}/{} mask {:X}", slot, target.BlendEnable != FALSE, static_cast<int>(target.SrcBlend),
                                static_cast<int>(target.DestBlend), static_cast<int>(target.BlendOp), static_cast<int>(target.SrcBlendAlpha),
                                static_cast<int>(target.DestBlendAlpha), static_cast<int>(target.BlendOpAlpha), target.RenderTargetWriteMask);
    }
  }
  const bool dual_source = target0.BlendEnable != FALSE
                           && std::ranges::any_of(std::array{target0.SrcBlend, target0.DestBlend, target0.SrcBlendAlpha, target0.DestBlendAlpha},
                                                  [](D3D11_BLEND blend_factor) { return blend_factor >= D3D11_BLEND_SRC1_COLOR; });
  draw.state += std::format(" dual source {}", dual_source);
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_ref = 0;
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_ref);
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS};
  if (depth_state) {
    depth_state->GetDesc(&depth_desc);
  }
  draw.state += std::format(" | depth {} func {} write {} stencil {} ref {} read {:X} write {:X} front {}/{}/{}/{}", depth_desc.DepthEnable != FALSE,
                            static_cast<int>(depth_desc.DepthFunc), depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL, depth_desc.StencilEnable != FALSE,
                            stencil_ref, depth_desc.StencilReadMask, depth_desc.StencilWriteMask, static_cast<int>(depth_desc.FrontFace.StencilFunc),
                            static_cast<int>(depth_desc.FrontFace.StencilPassOp), static_cast<int>(depth_desc.FrontFace.StencilFailOp),
                            static_cast<int>(depth_desc.FrontFace.StencilDepthFailOp));
  draw.writes_depth = depth_target != nullptr && !read_only_depth && depth_desc.DepthEnable != FALSE && depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
  ComPtr<ID3D11RasterizerState> raster;
  native->RSGetState(raster.GetAddressOf());
  D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
  if (raster) {
    raster->GetDesc(&raster_desc);
  }
  draw.state += std::format(" | cull {} ccw {} scissor {} bias {} slope {} clamp {}", static_cast<int>(raster_desc.CullMode),
                            raster_desc.FrontCounterClockwise != FALSE, raster_desc.ScissorEnable != FALSE, raster_desc.DepthBias,
                            raster_desc.SlopeScaledDepthBias, raster_desc.DepthBiasClamp);
  // The first reader: shadowmap_PS (its splits, fade and bounds: the game's shadow reach) and its atlas.
  if (row != nullptr && row->kind == ForwardKind::READER && state.atlas == 0) {
    ID3D11ShaderResourceView* atlas_view = nullptr;
    native->PSGetShaderResources(row->atlas_slot, 1, &atlas_view);
    const ComPtr<ID3D11Resource> atlas = ResourceOf(atlas_view);
    if (atlas_view != nullptr) {
      atlas_view->Release();
    }
    state.atlas = reinterpret_cast<uintptr_t>(atlas.Get());
    ID3D11Buffer* constants = nullptr;
    UINT first_constant = 0;
    UINT constant_count = 0;
    if (ComPtr<ID3D11DeviceContext1> context1; SUCCEEDED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
      context1->PSGetConstantBuffers1(row->shadow_slot, 1, &constants, &first_constant, &constant_count);
    } else {
      native->PSGetConstantBuffers(row->shadow_slot, 1, &constants);
    }
    if (constants != nullptr) {
      // g_fFadeRange at byte 544, g_iSplitCount 556, g_split_distances 576 (a float a register), g_split_uv_texture_bounds 656.
      const auto c = frame_trace::ReadBuffer<float>(native, constants, (first_constant * 16) + 544, 44);
      constants->Release();
      if (!c.empty()) {
        state.shadow_constants = std::format("ps {:08X} b{} atlas t{} {}: fade {} {}, split count {}, distances {} {} {} {} {}, bounds", pixel_shader,
                                             row->shadow_slot, row->atlas_slot, Describe(atlas.Get()), c[0], c[1], c[3], c[8], c[12], c[16], c[20], c[24]);
        for (size_t split = 0; split < 4; ++split) {
          state.shadow_constants += std::format(" ({} {} {} {})", c[28 + (4 * split)], c[29 + (4 * split)], c[30 + (4 * split)], c[31 + (4 * split)]);
        }
      }
    }
  }
  // The main view's depth, copied at its first census draw there; the replays on that copy (the draws on that depth).
  if (!state.depth && depth_resource && draw.main_view) {
    ComPtr<ID3D11Texture2D> source;
    D3D11_TEXTURE2D_DESC desc = {};
    D3D11_DEPTH_STENCIL_VIEW_DESC view_desc = {};
    depth_target->GetDesc(&view_desc);
    view_desc.Flags = 0;
    if (SUCCEEDED(depth_resource.As(&source))) {
      source->GetDesc(&desc);
      desc.CPUAccessFlags = 0;
      desc.MiscFlags = 0;
      if (SUCCEEDED(state.device->CreateTexture2D(&desc, nullptr, state.depth.GetAddressOf()))
          && SUCCEEDED(state.device->CreateDepthStencilView(state.depth.Get(), &view_desc, state.depth_view.GetAddressOf()))) {
        native->CopyResource(state.depth.Get(), source.Get());
        state.depth_source = reinterpret_cast<uintptr_t>(depth_resource.Get());
        state.depth_note = std::format("copied at draw {} ({})", index, Describe(depth_resource.Get()));
      } else {
        state.depth.Reset();
        state.depth_note = std::format("not copied ({})", Describe(depth_resource.Get()));
      }
    }
  }
  if (state.depth_view && reinterpret_cast<uintptr_t>(depth_resource.Get()) == state.depth_source) {
    std::array<D3D11_COMPARISON_FUNC, TESTS> functions = {depth_desc.DepthEnable != FALSE ? depth_desc.DepthFunc : D3D11_COMPARISON_ALWAYS,
                                                           D3D11_COMPARISON_ALWAYS, D3D11_COMPARISON_LESS, D3D11_COMPARISON_EQUAL};
    const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_OCCLUSION};
    std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> no_uavs = {};
    native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, state.depth_view.Get(), 0, static_cast<UINT>(no_uavs.size()), no_uavs.data(), nullptr);
    // No stream output for the replays (with the game's targets bound each would append its vertices to them).
    std::array<ID3D11Buffer*, D3D11_SO_BUFFER_SLOT_COUNT> stream_out = {};
    native->SOGetTargets(static_cast<UINT>(stream_out.size()), stream_out.data());
    std::array<ComPtr<ID3D11Buffer>, D3D11_SO_BUFFER_SLOT_COUNT> stream_out_refs;  // owned here (the Get added references)
    for (size_t slot = 0; slot < stream_out.size(); ++slot) stream_out_refs[slot].Attach(stream_out[slot]);
    const bool streams_out = std::ranges::any_of(stream_out, [](ID3D11Buffer* buffer) { return buffer != nullptr; });
    if (streams_out) {
      native->SOSetTargets(0, nullptr, nullptr);
    }
    for (size_t test = 0; test < TESTS; ++test) {
      const D3D11_DEPTH_STENCIL_DESC replay_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = functions[test]};
      ComPtr<ID3D11DepthStencilState> replay_state;
      if (FAILED(state.device->CreateDepthStencilState(&replay_desc, replay_state.GetAddressOf()))
          || FAILED(state.device->CreateQuery(&query_desc, draw.queries[test].GetAddressOf()))) {
        draw.queries[test].Reset();
        continue;
      }
      native->OMSetDepthStencilState(replay_state.Get(), 0);
      native->Begin(draw.queries[test].Get());
      if (indirect_buffer.handle != 0) {
        auto* arguments = reinterpret_cast<ID3D11Buffer*>(indirect_buffer.handle);
        if (std::string_view(kind) == "indirect indexed") {
          native->DrawIndexedInstancedIndirect(arguments, static_cast<UINT>(indirect_offset));
        } else {
          native->DrawInstancedIndirect(arguments, static_cast<UINT>(indirect_offset));
        }
      } else if (std::string_view(kind) == "indexed") {
        native->DrawIndexedInstanced(count, instances, first, base, first_instance);
      } else {
        native->DrawInstanced(count, instances, first, first_instance);
      }
      native->End(draw.queries[test].Get());
    }
    draw.replayed = true;
    // The game's again: its targets, UAVs (their counters kept), depth state, stream output (offset -1 = each buffer's
    // BufferFilledSize: the game's bind set it to the game's offset and its draws since moved it on, so the game appends
    // where it would have [D3D11: ID3D11DeviceContext::SOSetTargets, pOffsets; D3D11.3 functional spec section 14.4 Current
    // Stream Output Location: "defining the starting offset also redefines the BufferFilledSize value"]).
    std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT> keep = {};
    keep.fill(UINT32_MAX);
    native->OMSetRenderTargetsAndUnorderedAccessViews(colour_count, colours.data(), depth_target, colour_count,
                                                      static_cast<UINT>(uavs.size()) - colour_count, uavs.data() + colour_count, keep.data());
    native->OMSetDepthStencilState(depth_state.Get(), stencil_ref);
    if (streams_out) {
      std::array<UINT, D3D11_SO_BUFFER_SLOT_COUNT> append = {};
      append.fill(UINT32_MAX);
      native->SOSetTargets(static_cast<UINT>(stream_out.size()), stream_out.data(), append.data());
    }
  }
  state.census.push_back(std::move(draw));
}

inline bool OnDraw(reshade::api::command_list* cmd_list, uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance) {
  OnAnyDraw(cmd_list, "draw", vertex_count, instance_count, first_vertex, 0, first_instance, {0}, 0);
  return false;
}

inline bool OnDrawIndexed(reshade::api::command_list* cmd_list, uint32_t index_count, uint32_t instance_count, uint32_t first_index,
                          int32_t vertex_offset, uint32_t first_instance) {
  OnAnyDraw(cmd_list, "indexed", index_count, instance_count, first_index, vertex_offset, first_instance, {0}, 0);
  return false;
}

inline bool OnIndirect(reshade::api::command_list* cmd_list, reshade::api::indirect_command type, reshade::api::resource buffer, uint64_t offset,
                       uint32_t, uint32_t) {
  if (type == reshade::api::indirect_command::draw) {
    OnAnyDraw(cmd_list, "indirect", 0, 0, 0, 0, 0, buffer, offset);
  } else if (type == reshade::api::indirect_command::draw_indexed) {
    OnAnyDraw(cmd_list, "indirect indexed", 0, 0, 0, 0, 0, buffer, offset);
  }
  return false;
}

// The census frame's per-frame parts let go (not the device).
inline void Clear() {
  state.draws = 0;
  state.first_after_trace = UINT32_MAX;
  state.first_after_tonemap = UINT32_MAX;
  state.seen = 0;
  state.done = 0;
  state.steps.clear();
  state.fog.clear();
  state.census.clear();
  state.gbuffer = {};
  state.casters_before = {};
  state.casters = {};
  state.foliage_gbuffer = 0;
  state.grass_gbuffer = 0;
  state.depth_only.clear();
  state.other_readers.clear();
  state.depth.Reset();
  state.depth_view.Reset();
  state.depth_source = 0;
  state.depth_note = "no census draw had a depth target";
  state.shadow_constants = "no reader drew";
  state.atlas = 0;
  state.oit_heads.Reset();
  state.oit_nodes.Reset();
  state.oit.clear();
}

// Each present: starts a requested census frame, ends it, writes the file once its queries answered.
inline void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*, uint32_t,
                      const reshade::api::rect*) {
  const std::lock_guard lock(state.mutex);
  if (state.phase == Phase::IDLE || queue->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(queue->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if (context == nullptr || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (state.phase != Phase::REQUESTED && device != state.device) return;
  switch (state.phase) {
    case Phase::REQUESTED:
      Clear();
      state.device = device;
      state.phase = Phase::BEFORE;
      state.in_frame.store(true);
      break;
    case Phase::BEFORE:
      state.bridge_value = dlaa_bridge::bridge.value;
      state.phase = Phase::CENSUS;
      break;
    case Phase::CENSUS:
      state.in_frame.store(false);
      NoteSteps("after the last draw");
      NoteMotionInDraw();
      if (state.oit_nodes) {
        state.oit.push_back(std::format("at the present: {}", ReadLists(context)));
      }
      state.oit_heads.Reset();
      state.oit_nodes.Reset();
      state.depth.Reset();
      state.depth_view.Reset();
      state.presents_waited = 0;
      state.phase = Phase::READING;
      break;
    case Phase::READING: {
      const bool answered = std::ranges::all_of(state.census, [&](const Draw& draw) {
        return std::ranges::all_of(draw.queries, [&](const ComPtr<ID3D11Query>& query) {
          return !query || context->GetData(query.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
        });
      });
      if (!answered && ++state.presents_waited <= WAIT_PRESENTS) break;
      // The census read (the queries answered, or "-" where one gave nothing in WAIT_PRESENTS presents), the file written.
      const auto in = [](const Keys& keys, uint64_t mesh, uint64_t instance) {
        return std::format("{}/{}", keys.meshes.contains(mesh) ? "mesh" : "-", keys.instances.contains(instance) ? "instance" : "-");
      };
      const Keys none;
      const auto shadow_pass = state.depth_only.find(state.atlas != 0 ? state.atlas : static_cast<uintptr_t>(rt_scene::internal::shadow_map.load(std::memory_order_relaxed)));
      const Keys& sun_map = (shadow_pass != state.depth_only.end()) ? shadow_pass->second : none;
      constexpr std::array<const char*, 4> KINDS = {"reader", "twin", "never shadowed", "not sun-lit"};
      constexpr std::array<const char*, 4> FAMILIES = {"rigid", "units", "oit foliage", "water"};
      std::string text = std::format(
          "Forward census (G1 I0): {} draws this frame; the first after the trace {}, after the tone mapper {}; {} census draws.\n"
          "Depth: {}. shadowmap_PS: {}.\n"
          "Samples (pixels x MSAA): the draw replayed on the main view's depth copy with its own depth test, always, in front (LESS), on (EQUAL); "
          "behind = always - front - on.\n"
          "G-buffer / shadow pass: its mesh and its instance (mesh + placement) among this frame's G-buffer scene draws / the sun map's depth-only draws.\n\n"
          "draw\tps\tvs\tkind\tfamily\tset\tldr\tbuilds\tmain view\tafter trace\tafter occlusion\tafter tone mapper\tcommand\tcount\tinstances\t"
          "own\talways\tfront\ton\tbehind\tG-buffer\tshadow pass\ttargets\tstate\tsteps before\tafter fog\tblend class\tfree targets\tmotion in draw\tmesh in a shadow map\n",
          state.draws, state.first_after_trace, state.first_after_tonemap, state.census.size(), state.depth_note, state.shadow_constants);
      struct Sum {
        uint32_t draws = 0;
        uint32_t blending = 0;
        uint32_t writing_depth = 0;
        std::array<uint64_t, TESTS> pixels = {};
      };
      std::map<uint32_t, Sum> by_shader;
      uint32_t ldr_draws = 0;
      for (const auto& draw : state.census) {
        std::array<uint64_t, TESTS> pixels = {};
        std::array<bool, TESTS> read = {};
        for (size_t test = 0; test < TESTS; ++test) {
          read[test] = draw.queries[test] && context->GetData(draw.queries[test].Get(), &pixels[test], sizeof(uint64_t), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
        }
        const auto value = [&](size_t test) { return (draw.replayed && read[test]) ? std::to_string(pixels[test]) : std::string("-"); };
        const char* casts = "-";  // not blending
        if (draw.blends) {
          casts = "no";
          if (state.casters.meshes.contains(draw.mesh)) {
            casts = "this frame";
          } else if (state.casters_before.meshes.contains(draw.mesh)) {
            casts = "the last frame";
          }
        }
        const bool all = draw.replayed && std::ranges::all_of(read, [](bool done) { return done; });
        const std::string behind = all ? std::to_string(pixels[ALWAYS] - std::min(pixels[ALWAYS], pixels[FRONT] + pixels[ON])) : "-";
        text += std::format("{}\t{:08X}\t{:08X}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", draw.index, draw.pixel_shader,
                            draw.vertex_shader, draw.row != nullptr ? KINDS[static_cast<size_t>(draw.row->kind)] : "other forward",
                            draw.row != nullptr ? FAMILIES[static_cast<size_t>(draw.row->family)] : "-",
                            draw.row == nullptr ? "-" : (draw.row->set == ForwardSet::TDD ? "TDD" : "vanilla"), draw.row != nullptr && draw.row->ldr,
                            draw.row != nullptr ? draw.row->builds : "-", draw.main_view, draw.after_trace, draw.after_occlusion, draw.after_tonemap, draw.kind, draw.count,
                            draw.instances, value(OWN), value(ALWAYS), value(FRONT), value(ON), behind, in(state.gbuffer, draw.mesh, draw.instance),
                            in(sun_map, draw.mesh, draw.instance), draw.targets, draw.state, draw.steps == 0 ? "-" : StepNames(draw.steps), draw.after_fog,
                            draw.blend_class.empty() ? "no target" : draw.blend_class, draw.free_targets.empty() ? "-" : draw.free_targets, draw.motion_in_draw, casts);
        auto& sum = by_shader[draw.pixel_shader];
        ++sum.draws;
        sum.blending += draw.blends ? 1 : 0;
        sum.writing_depth += draw.writes_depth ? 1 : 0;
        for (size_t test = 0; test < TESTS; ++test) sum.pixels[test] += read[test] ? pixels[test] : 0;
        ldr_draws += (draw.row != nullptr && draw.row->ldr) ? 1 : 0;
      }
      text += "\nBy pixel shader: ps, draws, pixels own / always / front / on, draws blending / writing depth\n";
      std::string both_ways;
      for (const auto& [shader, sum] : by_shader) {
        text += std::format("{:08X}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", shader, sum.draws, sum.pixels[OWN], sum.pixels[ALWAYS], sum.pixels[FRONT], sum.pixels[ON],
                            sum.blending, sum.writing_depth);
        if (sum.blending != 0 && sum.blending != sum.draws) {
          both_ways += std::format(" {:08X} ({} of {})", shader, sum.blending, sum.draws);
        }
      }
      text += std::format("\nDrawn both blending and not (blending of all draws):{}.\n", both_ways.empty() ? " none" : both_ways);
      UINT rgba32f = 0;
      state.device->CheckFormatSupport(DXGI_FORMAT_R32G32B32A32_FLOAT, &rgba32f);
      text += std::format("Device: feature level {:X}, RGBA32F targets blend {}.\n", static_cast<uint32_t>(state.device->GetFeatureLevel()),
                          (rgba32f & D3D11_FORMAT_SUPPORT_BLENDABLE) != 0);
      text += "Fog pass:";
      for (const auto& pass : state.fog) text += " " + pass;
      text += state.fog.empty() ? " none this frame.\n" : "\n";
      text += "The helper's requests and the add-on's steps this frame:\n";
      for (const auto& steps : state.steps) text += "  " + steps + "\n";
      text += state.steps.empty() ? "  none.\n" : "";
      text += std::format("HDR-off (gamma_correct_ldr) row draws: {}.\n", ldr_draws);
      text += std::format("G-buffer scene draws before the trace: {} ({} meshes, {} instances); foliage {}, grass {}.\n", state.gbuffer.draws,
                          state.gbuffer.meshes.size(), state.gbuffer.instances.size(), state.foliage_gbuffer, state.grass_gbuffer);
      text += std::format("Draws into shadow maps: {} this frame ({} meshes), {} the last one ({} meshes).\n", state.casters.draws,
                          state.casters.meshes.size(), state.casters_before.draws, state.casters_before.meshes.size());
      text += "Scene shaders' depth-only draws by depth target (the sun map's is the shadow pass):\n";
      for (const auto& [target, keys] : state.depth_only) {
        text += std::format("  {}{}: {} draws, {} meshes, {} instances\n", keys.target, target == state.atlas ? " (the readers' atlas)" : "", keys.draws,
                            keys.meshes.size(), keys.instances.size());
      }
      text += "Other pixel shaders reading a sun atlas (no census row, no sun draw): ";
      for (const auto& [shader, draws] : state.other_readers) text += std::format("{:08X} x{} ", shader, draws);
      text += state.other_readers.empty() ? "none.\n" : "\n";
      text += std::format("OIT lists by batch ({} batches, every one read):\n", state.oit.size());
      for (const auto& batch : state.oit) text += "  " + batch + "\n";
      if (state.oit.empty()) {
        text += "  none (no OIT draw with heads and nodes, or Alpha Blend OIT off).\n";
      }
      std::wstring exe(32768, L'\0');
      exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
      const auto path = std::filesystem::path(exe).parent_path() / "tw_forward_census.txt";
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      file.close();
      if (file.fail()) {
        renodx::utils::log::e(std::format("[Total War] Forward census: {} census draws of {} draws, NOT saved: {} could not be written.", state.census.size(),
                                          state.draws, renodx::utils::path::ToUtf8(path)));
      } else {
        renodx::utils::log::i(std::format("[Total War] Forward census: {} census draws of {} draws, saved to {}.", state.census.size(), state.draws,
                                          renodx::utils::path::ToUtf8(path)));
      }
      Clear();
      state.device.Reset();
      state.phase = Phase::IDLE;
      break;
    }
    case Phase::IDLE:
      break;
  }
}

// Each Present's end. Frame Generation asks for its present in ReShade's reshade_present, after the present event: here it
// goes to the frame that ends, and the census frame's count starts after the last one's.
inline void OnFinishPresent(reshade::api::command_queue*, reshade::api::swapchain*) {
  const std::lock_guard lock(state.mutex);
  if (state.phase == Phase::CENSUS && state.draws == 0) {
    state.bridge_value = dlaa_bridge::bridge.value;
  } else if (state.phase == Phase::READING && state.presents_waited == 0) {
    NoteSteps("after the present event");
  }
}

// The run's device going away, or the add-on unloading (nullptr): nothing running, everything let go.
inline void OnDestroyDevice(reshade::api::device* destroyed) {
  const std::lock_guard lock(state.mutex);
  if (destroyed != nullptr) {
    if (destroyed->get_api() != reshade::api::device_api::d3d11) return;
    auto* native = reinterpret_cast<ID3D11Device*>(destroyed->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native != state.device.Get()) return;
  }
  if (state.phase != Phase::IDLE) {
    renodx::utils::log::w("[Total War] Forward census: stopped (the device went away or the add-on unloaded), nothing saved: run it again.");
  }
  state.in_frame.store(false);
  state.phase = Phase::IDLE;
  Clear();
  state.device.Reset();
}

}  // namespace internal

// `suns`: the add-on's sun draws (kept while installed: their pixel shaders read the atlas and are no forward rows).
inline void Install(std::span<const light_bounce::SunDraw> suns) {
  {
    const std::lock_guard lock(internal::state.mutex);
    internal::state.suns = suns;
  }
  reshade::register_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::register_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
  reshade::register_event<reshade::addon_event::draw_or_dispatch_indirect>(internal::OnIndirect);
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::register_event<reshade::addon_event::finish_present>(internal::OnFinishPresent);
  reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::draw>(internal::OnDraw);
  reshade::unregister_event<reshade::addon_event::draw_indexed>(internal::OnDrawIndexed);
  reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(internal::OnIndirect);
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::unregister_event<reshade::addon_event::finish_present>(internal::OnFinishPresent);
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
  internal::OnDestroyDevice(nullptr);
  const std::lock_guard lock(internal::state.mutex);
  internal::state.suns = {};
}

inline renodx::utils::settings::Setting* Button(const std::string& section) {
  return new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::BUTTON,
      .label = "Forward Census (One Frame)",
      .section = section,
      .tooltip = "The next frame's forward draws (units, buildings, water, leaves, decals, particles), saved as tw_forward_census.txt\n"
                 "next to the game's exe (a pause while it reads them; the outcome in ReShade.log).",
      // The next frame's census (none while one runs).
      .on_change = []() {
        const std::lock_guard lock(internal::state.mutex);
        if (internal::state.phase == internal::Phase::IDLE) {
          internal::state.phase = internal::Phase::REQUESTED;
        }
      },
  };
}

}  // namespace twattila::forward_census
