/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <functional>
#include <list>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./dxbc.hpp"
#include "./view_share.hpp"

// While rays are traced, every opaque draw writes its own view depth, as NVIDIA's G-buffer draws do [NV: RTXDI FullSample
// RasterizedGBuffer.hlsl:119, :204 o_viewDepth; the place is the pixel's ray x it, GBufferHelpers.hlsli:101-113]: the 24-bit depth
// rounds a place by 1.4 to 4 mm at 10 m and by up to half a metre at 1 km. The game's pixel shaders that draw a surface are patched as it creates them
// (dxbc.hpp AddSurfaceTargets); object_motion.hpp binds the targets, a draw without them is as before.
namespace twattila::drawn_surface {

// The pixel shaders of the opaque draws into the scene's depth (Attila's and The Dawnless Days', sorted), the ground's meshes and the campaign's
// sky dome too. Not among them: the full-screen ground passes and the ropes' (surface_export.hpp).
constexpr std::array<uint32_t, 607> SHADERS = {{
    0x0056B78Cu, 0x0069F57Au, 0x00A9A07Au, 0x015AD59Bu, 0x01ACD6C2u, 0x0294692Cu, 0x02BEF2EDu, 0x030FE2FFu, 0x03F11094u, 0x04451F97u,
    0x048A7794u, 0x04A72F60u, 0x05A111E1u, 0x05E374A0u, 0x05E7101Au, 0x05EB66BAu, 0x065047B4u, 0x066D6CEEu, 0x066ED02Cu, 0x078FE2F8u,
    0x091B7B98u, 0x092FAE7Du, 0x09498A96u, 0x0A1ABF27u, 0x0A8BBC5Fu, 0x0A8C9BC0u, 0x0B2E4EF3u, 0x0B3C3CF2u, 0x0B8D7D8Du, 0x0C6FF9DEu,
    0x0CB448B3u, 0x0D3BD043u, 0x0D72F8E1u, 0x0D90A81Du, 0x0E00C067u, 0x0E5307A6u, 0x1018EC96u, 0x108F6C71u, 0x109870CBu, 0x1124A46Au,
    0x11866356u, 0x11CD57DDu, 0x11ECCC2Du, 0x11EF5BB2u, 0x1259BC90u, 0x125A0DD5u, 0x14318BB9u, 0x14CB6E11u, 0x14F490DAu, 0x1510CB48u,
    0x153D2C2Fu, 0x1581D9A8u, 0x1581EC45u, 0x15E70F61u, 0x168730FFu, 0x16E19302u, 0x16E43D59u, 0x1733561Bu, 0x177E6A22u, 0x17AA8426u,
    0x1875F130u, 0x18CEF270u, 0x18D5D4C1u, 0x18FF7787u, 0x197D701Eu, 0x197EACB8u, 0x19A17880u, 0x1A9D1B96u, 0x1AC349E1u, 0x1AC82C71u,
    0x1B0A790Cu, 0x1B33A204u, 0x1B80629Cu, 0x1C00E2A7u, 0x1C4B7EA9u, 0x1C7598CAu, 0x1C96B68Cu, 0x1CC768B8u, 0x1EA6335Cu, 0x1EC6B741u,
    0x1EE04E09u, 0x1EE6AEC5u, 0x1F407A91u, 0x2088014Fu, 0x20C2F9F5u, 0x20C7AB1Fu, 0x21398457u, 0x215FFA4Cu, 0x21D2EC72u, 0x220C5180u,
    0x2269DA4Fu, 0x22F7372Au, 0x2335CB37u, 0x23757057u, 0x23805C7Cu, 0x239963D1u, 0x23A8968Du, 0x23B830E4u, 0x2402AF6Eu, 0x242A1BF7u,
    0x24306826u, 0x24B20769u, 0x24C09B83u, 0x24CAE10Bu, 0x2532BEB1u, 0x25C30DB1u, 0x263F23D6u, 0x28A81CD9u, 0x28C3EAD4u, 0x29482F73u,
    0x2A0DA9AEu, 0x2A6680CCu, 0x2AD222AEu, 0x2B6C69FEu, 0x2B7D2720u, 0x2BD79C89u, 0x2BD86A89u, 0x2BE3B636u, 0x2C3EA513u, 0x2C92CFCEu,
    0x2D4B1E78u, 0x2DAAE81Fu, 0x2E69BF8Eu, 0x2E9F5935u, 0x2F00CD77u, 0x2F59B3DAu, 0x2FCED6CBu, 0x301DB1B5u, 0x31BB180Au, 0x31D655F4u,
    0x31F4840Eu, 0x331434C5u, 0x333ECE21u, 0x33758F15u, 0x3396177Du, 0x348BD5C1u, 0x354FB5D6u, 0x3629E93Bu, 0x36DE4DD3u, 0x370647E9u,
    0x37191008u, 0x3782B858u, 0x3790260Au, 0x38F44C12u, 0x39F985CDu, 0x3A299B4Cu, 0x3A7472C5u, 0x3BCC202Bu, 0x3BD3FC99u, 0x3BEA4B40u,
    0x3C06254Du, 0x3C1933B5u, 0x3C20CD39u, 0x3C9421DEu, 0x3D7ED953u, 0x3EA5229Eu, 0x3ECE23B2u, 0x3EF5FA61u, 0x3FE6A9E7u, 0x4017CDE2u,
    0x40593CDBu, 0x406260DDu, 0x41293490u, 0x41311B0Au, 0x416891E1u, 0x431C6548u, 0x44DC5130u, 0x450F6992u, 0x45A698A6u, 0x45C72D95u,
    0x45D2BF7Fu, 0x474000C4u, 0x476492B5u, 0x4804EBB2u, 0x48582FE0u, 0x48FE99FAu, 0x4918D429u, 0x4A2A905Du, 0x4B7ECF95u, 0x4CD6BFC9u,
    0x4D25E7A7u, 0x4E538ABDu, 0x4E9EDE79u, 0x4F795768u, 0x4FF93E6Du, 0x50227712u, 0x50EA0BB4u, 0x5120D9A4u, 0x5153111Du, 0x51AD7D1Bu,
    0x51D3A9AAu, 0x52228234u, 0x523D187Fu, 0x525E78EAu, 0x52A7B437u, 0x52C47574u, 0x54692C3Fu, 0x5501E8CAu, 0x5560D020u, 0x55DD232Bu,
    0x55E5BD43u, 0x561D2590u, 0x564CCC1Eu, 0x56DC88E4u, 0x56DE86E2u, 0x573A7EF3u, 0x5744428Du, 0x574936ADu, 0x57591D38u, 0x5761AEE1u,
    0x5809731Cu, 0x58871B52u, 0x58BCF4AEu, 0x594D76EAu, 0x5956D876u, 0x59D5D7F0u, 0x59E5F1B0u, 0x59F3A5EAu, 0x5A2A4FCAu, 0x5AD9FB23u,
    0x5B1C190Bu, 0x5B7A9F80u, 0x5C18A800u, 0x5CB9A865u, 0x5D0C5C46u, 0x5D0CAACCu, 0x5DB46D68u, 0x5DE443D2u, 0x5EED3C36u, 0x5F0A0FFDu,
    0x5F0DAA14u, 0x5F850EFBu, 0x5FEC953Eu, 0x5FF69158u, 0x60560243u, 0x613FCA73u, 0x61730AA7u, 0x61CD6092u, 0x621FE74Fu, 0x6271F240u,
    0x62BA6B37u, 0x62E52AFDu, 0x63309D37u, 0x63770DE9u, 0x640BD1E7u, 0x64E867AFu, 0x6583F5D8u, 0x6613B215u, 0x661E61E8u, 0x662F0547u,
    0x66A369EDu, 0x67055FF1u, 0x677ECCFEu, 0x683069EAu, 0x696291F6u, 0x699BCE94u, 0x69C07080u, 0x6A12625Au, 0x6AC2E023u, 0x6B07C7D5u,
    0x6B0868CDu, 0x6D054CADu, 0x6D717B4Au, 0x6E215FB2u, 0x6E634CBAu, 0x6EC2D95Fu, 0x6F37D4B5u, 0x706C6700u, 0x7115BA00u, 0x72BB6C94u,
    0x73195C3Cu, 0x74198B0Fu, 0x742B695Cu, 0x747C526Fu, 0x74A3660Bu, 0x74AAF9ADu, 0x74C0B67Du, 0x75F9138Cu, 0x77CB4EEDu, 0x77EB1C4Cu,
    0x7864CDC8u, 0x788B4A4Eu, 0x789B6AA8u, 0x78FC6631u, 0x7AC17F0Au, 0x7B01A295u, 0x7B046AB1u, 0x7B0FF908u, 0x7B58375Cu, 0x7BC34D3Du,
    0x7CBAFFD5u, 0x7CD688A6u, 0x7D6AFE41u, 0x7DDCF051u, 0x7DE3E9ADu, 0x7E215D19u, 0x7F56C506u, 0x7FBEDFC4u, 0x8031443Au, 0x8121CDD6u,
    0x82339694u, 0x82C6EE8Bu, 0x82FF1DB5u, 0x83C1DD32u, 0x841E2233u, 0x84994418u, 0x851BACACu, 0x8524996Cu, 0x8524F338u, 0x8575BBE1u,
    0x85C25FF9u, 0x865338E2u, 0x866EC96Eu, 0x86BA29A7u, 0x875E02F2u, 0x879A8AFDu, 0x87DD3DC3u, 0x88ECAF9Au, 0x88F3796Du, 0x896275FAu,
    0x89EA028Au, 0x8A031046u, 0x8A1DBDD5u, 0x8A589AC0u, 0x8AC23A52u, 0x8B26BFE0u, 0x8B2A5853u, 0x8B6D36E6u, 0x8BE8C498u, 0x8C335013u,
    0x8C501D38u, 0x8CAC9102u, 0x8CFC9F30u, 0x8D6387CFu, 0x8D8F67DEu, 0x8DA18060u, 0x8DDE5948u, 0x8EC2FF64u, 0x8F50BDF2u, 0x8F8048F4u,
    0x8F8DCCC5u, 0x8FCC1EE1u, 0x9049D007u, 0x90597242u, 0x91AA95E1u, 0x920E9860u, 0x92C84BDBu, 0x93ADD354u, 0x93C95E3Cu, 0x940D83F4u,
    0x9411DB95u, 0x941EB201u, 0x942CC36Du, 0x9436471Bu, 0x95BD2B3Du, 0x95D2D4C6u, 0x95F8D153u, 0x96167571u, 0x96E13802u, 0x97E25705u,
    0x98574542u, 0x99083494u, 0x99C223BFu, 0x99E7C17Au, 0x99F547DEu, 0x9A0630CEu, 0x9A28ABA3u, 0x9A7A355Eu, 0x9AADEE6Bu, 0x9ADFBCB6u,
    0x9C1C2252u, 0x9C38C3D8u, 0x9CA568C6u, 0x9CF1D71Bu, 0x9D212D26u, 0x9D2D0AFBu, 0x9D4B9483u, 0x9D5903B6u, 0x9DF016D2u, 0x9DF7EDE7u,
    0x9E83961Fu, 0x9E8F8E74u, 0x9ED6D652u, 0x9EF52CACu, 0x9F1EDB3Bu, 0x9F97C9E2u, 0xA01EEF45u, 0xA076F18Au, 0xA0C5496Cu, 0xA1170369u,
    0xA130A3B1u, 0xA140EFBAu, 0xA1534802u, 0xA196A465u, 0xA28DD268u, 0xA2AA8862u, 0xA2FDC7F0u, 0xA2FFDE1Au, 0xA38BB33Fu, 0xA3BE1B1Au,
    0xA478CAB3u, 0xA482BA91u, 0xA49B6D41u, 0xA4B53502u, 0xA4B8BF68u, 0xA4C87797u, 0xA5F682ECu, 0xA6AC0F81u, 0xA70C41EBu, 0xA7C32BB8u,
    0xA8168F0Cu, 0xA840B847u, 0xA89FC424u, 0xA9582299u, 0xA9BA5A21u, 0xAAE52888u, 0xAAE91B95u, 0xABA095DCu, 0xABAD9012u, 0xACAE1C55u,
    0xAEDDA803u, 0xAF579584u, 0xB0977F05u, 0xB1DE96D0u, 0xB26788DAu, 0xB532876Eu, 0xB60E543Au, 0xB65C5EF7u, 0xB6A42293u, 0xB6B1AC58u,
    0xB71C1D99u, 0xB73E79EAu, 0xB78A7E98u, 0xB7B0688Du, 0xB7E17440u, 0xB80057C6u, 0xB866973Eu, 0xB86CB3E9u, 0xB8EEA79Eu, 0xBA2A6179u,
    0xBB030B72u, 0xBB381C44u, 0xBB4B5936u, 0xBB883B12u, 0xBBBDFDE2u, 0xBC28CE1Bu, 0xBC69973Bu, 0xBC7421A0u, 0xBD245A09u, 0xBD3C1E56u,
    0xBE4F46B9u, 0xBE51C839u, 0xBE73BF09u, 0xBEEC37EFu, 0xBEFDC3F9u, 0xBF0E1549u, 0xBF56A91Fu, 0xBF5923EBu, 0xC000EF5Du, 0xC1822803u,
    0xC1DC689Du, 0xC20FE4D2u, 0xC220BF1Eu, 0xC2218373u, 0xC27F35DCu, 0xC2A6F2FDu, 0xC3057069u, 0xC3144AD4u, 0xC3728871u, 0xC3F9DEF7u,
    0xC4255BE2u, 0xC432D4BEu, 0xC4457EC4u, 0xC46D33B1u, 0xC4AED9ABu, 0xC4D9C3CCu, 0xC515FCD2u, 0xC52BDF44u, 0xC547A3BAu, 0xC5E213ACu,
    0xC625583Au, 0xC64A7A31u, 0xC650CB59u, 0xC6868D8Au, 0xC85DD331u, 0xC8B21607u, 0xC9FBACCBu, 0xCA5FC4C4u, 0xCA9A7075u, 0xCAC1C443u,
    0xCACD9B8Eu, 0xCB1AB32Fu, 0xCB384CACu, 0xCBADF846u, 0xCCA54CBDu, 0xCE6F17A1u, 0xCEC593C4u, 0xCECDA82Au, 0xCF475F6Du, 0xCFF8C27Eu,
    0xD0A0255Au, 0xD10E84C7u, 0xD270E2E6u, 0xD2C68515u, 0xD31C766Eu, 0xD37C0607u, 0xD480FFA4u, 0xD52760C4u, 0xD5668711u, 0xD57AB7C0u,
    0xD5ABA922u, 0xD5DC3322u, 0xD5EB77F1u, 0xD6163183u, 0xD63DD3C3u, 0xD647EB4Du, 0xD695ECB3u, 0xD7CA6ED1u, 0xD7F5A6DCu, 0xD96EA830u,
    0xDA01EA3Fu, 0xDA7B1ABCu, 0xDB17E286u, 0xDB830D45u, 0xDC717A92u, 0xDCB6F43Bu, 0xDCC30AB7u, 0xDD85EE06u, 0xDDF8DF8Du, 0xDE5373D7u,
    0xDEBD1020u, 0xDF0C11B9u, 0xDF0D149Eu, 0xDF92B6EDu, 0xE03429AEu, 0xE06CE4C6u, 0xE076B1CFu, 0xE0D24DBBu, 0xE0D9788Du, 0xE143CF41u,
    0xE2291015u, 0xE2477925u, 0xE28CFB20u, 0xE31E1F10u, 0xE39EBF7Bu, 0xE3D1634Eu, 0xE48CDCC0u, 0xE4ECBF7Du, 0xE595FC48u, 0xE5A5F801u,
    0xE5A7FEE6u, 0xE5C4BCF6u, 0xE7210E5Du, 0xE74FA5EFu, 0xE7AE71FEu, 0xE8E42C03u, 0xE8FFBC07u, 0xE91382B4u, 0xE928D4B8u, 0xE9F95198u,
    0xEBD63231u, 0xEC4F94A8u, 0xEC787961u, 0xED1DF335u, 0xED40D015u, 0xED4FC20Fu, 0xEDBF9EC6u, 0xEDCD6CC3u, 0xEE9171B5u, 0xEF42E265u,
    0xEFA58B76u, 0xF02024F5u, 0xF03A59BEu, 0xF0A6A81Fu, 0xF0AB2808u, 0xF0B084E0u, 0xF0CC9E66u, 0xF11164CEu, 0xF16834C6u, 0xF2CCE62Au,
    0xF348EED4u, 0xF485A68Fu, 0xF6BED31Bu, 0xF6E184C0u, 0xF73222D6u, 0xF7561E3Au, 0xF7E3D5C9u, 0xF80F44BEu, 0xF913DFE8u, 0xFA479BDCu,
    0xFAD05991u, 0xFB375073u, 0xFBC7499Au, 0xFBC985D8u, 0xFBD501F7u, 0xFBD6E489u, 0xFC9677A1u, 0xFCE52C6Eu, 0xFDB701A0u, 0xFE042427u,
    0xFE75A608u, 0xFEE0FF12u, 0xFF1C02CCu, 0xFF43E3F8u, 0xFF85C357u, 0xFF8F4ECDu, 0xFF9A9D05u,
}};

// Of them the plants': grass, leaves, far trees, the campaign map's trees and plants. They are lit alike from both sides, so a ray's rule
// for solid faces is not theirs [NV: dx12_forest scene\light_sampling.h:141-187, a torch by the triangle's normal: a leaf's matt light alone;
// NRD-Sample_1222 RaytracingShared.hlsli:1037, :1229 the same by the vertex normal: the matt light of a leaf may come through it, its shine may not;
// dx12_forest raytrace_beauty_gi.rgen.hlsl:657-660: a leaf card's light is two-sided]. Trunks and branches are solid; cloth is not in it.
constexpr std::array<uint32_t, 38> PLANTS = {{
    0x0294692Cu, 0x0B3C3CF2u, 0x125A0DD5u, 0x14CB6E11u, 0x177E6A22u, 0x23A8968Du, 0x24306826u, 0x24CAE10Bu, 0x39F985CDu, 0x3A7472C5u,
    0x57591D38u, 0x613FCA73u, 0x75F9138Cu, 0x7B0FF908u, 0x8BE8C498u, 0x99C223BFu, 0xA196A465u, 0xBC7421A0u, 0xBD3C1E56u, 0xC220BF1Eu,
    0xC4457EC4u, 0xCA5FC4C4u, 0xCCA54CBDu, 0xCECDA82Au, 0xD0A0255Au, 0xD270E2E6u, 0xD5ABA922u, 0xDB830D45u, 0xE0D24DBBu, 0xE74FA5EFu,
    0xE8FFBC07u, 0xEF42E265u, 0xEFA58B76u, 0xF03A59BEu, 0xF0CC9E66u, 0xF348EED4u, 0xFC9677A1u, 0xFCE52C6Eu,
}};
static_assert(std::ranges::is_sorted(SHADERS) && std::ranges::is_sorted(PLANTS) && std::ranges::includes(SHADERS, PLANTS));

inline bool Listed(uint32_t hash) { return std::ranges::binary_search(SHADERS, hash); }
inline bool Plant(uint32_t hash) { return std::ranges::binary_search(PLANTS, hash); }

// What a shader writes in place of its triangle's normal (dxbc.hpp FACE_MARKS), 0: the normal. Both are cards turned to the camera or the sun, whose
// plane is no surface of what they show: the eight far trees' (the game's four and The Dawnless Days' four), the three flat soldiers'.
constexpr uint32_t FaceMark(uint32_t hash) {
  constexpr std::array<uint32_t, 8> FAR_TREES = {0x14CB6E11u, 0x24CAE10Bu, 0x3A7472C5u, 0xBD3C1E56u,
                                                 0xC4457EC4u, 0xCCA54CBDu, 0xCECDA82Au, 0xE0D24DBBu};
  constexpr std::array<uint32_t, 3> FLAT_SOLDIERS = {0x85C25FF9u, 0xACAE1C55u, 0xF0A6A81Fu};
  if (std::ranges::binary_search(FAR_TREES, hash)) return dxbc::FACE_FAR_TREE;
  if (std::ranges::binary_search(FLAT_SOLDIERS, hash)) return dxbc::FACE_FLAT_SOLDIER;
  return 0u;
}

namespace internal {

// A patched shader and its code as it came (another patch's on the game's), kept: the game may create it again.
struct Patched {
  uint32_t hash = 0;
  std::vector<uint8_t> before;
  std::vector<uint8_t> after;  // empty: refused
};

struct Runtime {
  std::shared_mutex mutex;
  std::list<Patched> patched;  // their bytes stay where they are
};

static Runtime runtime;

// The game's surface shaders with their surface, and its blend states: a solid one writes it (the game's own closes the entries it has no
// target for: most of its surfaces, its far trees and the depth-first pass of the campaign's), one that blends leaves what the surface under it wrote.
inline bool OnCreatePipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                             const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type == reshade::api::pipeline_subobject_type::blend_state) {
      auto* blend = static_cast<reshade::api::blend_desc*>(subobject.data);
      if (blend == nullptr) continue;
      if (std::ranges::none_of(blend->blend_enable, std::identity{})) {
        for (const uint32_t target : {dxbc::FACE_TARGET, dxbc::MOTION_DEPTH_TARGET}) {
          uint8_t& written = blend->render_target_write_mask[target];
          modified = modified || written != 0xF;
          written = 0xF;
        }
        continue;
      }
      for (const uint32_t target : {dxbc::FACE_TARGET, dxbc::MOTION_TARGET, dxbc::MOTION_DEPTH_TARGET}) {
        blend->blend_enable[target] = false;
        blend->render_target_write_mask[target] = 0;
      }
      modified = true;
      continue;
    }
    if (subobject.type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    auto* desc = static_cast<reshade::api::shader_desc*>(subobject.data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    // The game's hash, also of a shader another patch changed first (the render scale's reads, the grass fade).
    const uint32_t hash = view_share::OriginalHash(desc->code).value_or(renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
    if (!Listed(hash)) continue;
    const std::unique_lock lock(runtime.mutex);
    auto known = std::ranges::find_if(runtime.patched, [&](const Patched& patched) { return patched.hash == hash && std::ranges::equal(patched.before, code); });
    if (known == runtime.patched.end()) {
      known = runtime.patched.insert(known, {.hash = hash, .before = {code.begin(), code.end()}, .after = dxbc::AddSurfaceTargets(code, Plant(hash), FaceMark(hash))});
      if (known->after.empty()) {
        renodx::utils::log::w(std::format("[Total War] Exact places: shader 0x{:08X} could not be patched, its places come from the scene's depth.", hash));
      }
    }
    if (known->after.empty()) continue;
    view_share::Repatched(desc->code, known->after.data(), hash);
    desc->code = known->after.data();
    desc->code_size = known->after.size();
    modified = true;
  }
  return modified;
}

}  // namespace internal

// A shader's code as it came, for the one made of it here (`code`, by its place: the bytes the game's device got), else `code`.
inline std::span<const uint8_t> CodeBefore(std::span<const uint8_t> code) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto known = std::ranges::find_if(internal::runtime.patched, [&](const auto& patched) { return !patched.after.empty() && patched.after.data() == code.data(); });
  return (known != internal::runtime.patched.end() ? std::span<const uint8_t>(known->before) : code);
}

// Before the game creates its shaders, after every other patch of them.
inline void Install() { renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline); }
inline void Uninstall() { renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline); }

}  // namespace twattila::drawn_surface
