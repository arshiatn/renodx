// rt_material.hlsli's decode against the game's own G-buffer pixel shaders on the GPU (R-2386, the design's section 9). Each of
// the game's writers with a form (rt_material_form_table.hpp; vanilla's and TDD's) draws one triangle over 64 x 64 pixels from
// its pack's bytes (tw_hit_materials/truth.hpp binds it), its inputs made of the words a hit keeps, by the rules of
// rt_material_inputs.hpp, in doubles; decode.hlsl unpacks the same words at the same points.
// D1 every texel the game writes: colour, specular colour, reflectance, F0 and gloss within 2/255, the normal within 1 degree.
//    Left out: texels where the game's own answer moves by more than half of that when each input moves by one part in a million
//    (all to one side, or each to its own), 0.5 % of a writer's at most.
// D2 the alpha cuts where the game's shader cuts; the writers whose depth pre-pass cut them (CUT_BEFORE) have the form of the
//    sibling that cuts; the game cuts something with every other writer that can.
// D3 is RUNS: weather, snow, time, the editor's view without maps, fades.
// D4 skin: F0 its reflectance, grey, its own gloss (roughness 1 - it as its map stores it, R-3030), its colour whole over 1 - F0; grass has no shine:
//    F0 0, metalness 0, roughness 1, its colour whole; the floor Remix's legacy surface. CONTROLS (D5): skin of F0 0.04; skin's colour
//    x (1 - reflectance); Remix's pair on grass.
// D4b the matte light beside the shine is what the game's own lights take of the writer's texel, colour x (1 - reflectance), skin's whole, within
//    2/255. CONTROL: the weight 1 - the largest F0, on every writer whose own numbers can show it.
// D5 CONTROLS (Fault): each fails on every writer that has the part.
//    The second colour map (s_ambient_map): all SECOND_WRITERS that read it have it in their form and no other, and each sees every fault of it.
// D6 what the G-buffer does not show: FireWeight of the inputs a hit hands on is the glow in the colour of D1, within 2/255 of the
//    brightest one's; the fire map is read where FireUv of the form it hands on says; an instance dissolves and fades by its words.
// D7 a layer's map that is not on the card (MaterialMissing) leaves the layer out; grass whose writer binds no dissolve map is not
//    cut away. CONTROLS: 0 for the dirt map, 0 for the dissolve map.
// D8 each map is read at the level of its own place: the area it covers as the hit moves. CONTROL: the first UV's level for all.
// D9 grass over its ground: the game's blend of a blade onto it (source alpha, on the roots the G-buffer keeps), with the weight its own
//    shader wrote, at Grass Height Distance 1 and 2, within 2/255. CONTROLS: the plain colours blended; the distance's word left 0; g_alpha 0.
// D10 the campaign's fog of war: every writer with s_shroud, D1's cases once more with the game's own switch on, its map a ramp to the far
//    corner or from it, a world a little smaller than the triangle: the middle, each of the four edges and outside. The same bars. The
//    writers with the map are those with MATERIAL_SHROUD and no other. CONTROLS: without the bit; without the inset; a map that wraps;
//    the factor before the snow (another build of decode.hlsl).
// B1, B3 (run.ps1 -Old, -New): two trees' decode.hlsl, both compiled with /Gis, give the same numbers for every case, to the bit, the normal
//    within 1e-6; and a layer whose factor is 0 is not read in the new one. Faults: each in the new tree's rt_material.hlsli.
// L3 the address modes: a texture through the sampler that the four bits beside its number name (address.hlsl), and through the
//    game's own, from UV -2 to 3, within 1/255. CONTROLS: a clamped texture read with wrap; U and V the other way round. A decal
//    array's layer by MaterialTexture is the one D3D reads, slices from -2 to 14 of 5. CONTROL: not held to the last.
// NVIDIA room: none: the game's own pixel shaders are the truth. Looked at: Khronos' MetalRoughSpheresNoTextures (rooms.py balls, row nv_room_balls),
// RTXPT's convergence-test (plain).
// decode_tests.exe <the census's packs: the shaders the dump lacks> <the dump of the game's shaders> <decode.cso> <address.cso> <the build with the factor before the snow> [a writer's hash or 0] [<old.cso> <new.cso>]
#include "../tw_device.hpp"

#include "../tw_hit_materials/truth.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>

#include "../../src/games/twattila/rt_material_form_table.hpp"
#include "./bench.hpp"

using namespace decode_bench;

static int failures = 0;
static void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) ++failures;
}

static std::vector<uint8_t> Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

constexpr float LAYER_BAR = 1e-4f;  // D7
constexpr float LEVEL_BAR = 0.05f;  // D8
constexpr float SURFACE_BAR = 1e-5f;  // D4
constexpr size_t SECOND_WRITERS = 32;  // rigidambientmap*'s: 16 of the game's, 16 of The Dawnless Days'
constexpr size_t SECOND_FIRE_WRITERS = 16;
enum class Fault : uint8_t {
  NONE,
  NO_FACTION,
  NO_DECAL,
  NO_DIRT,
  NO_BLOOD,
  NO_FIRE,
  NO_RAIN,
  NO_SNOW,
  REFLECTANCE_ONE,
  F0_WITHOUT_REFLECTANCE,
  OTHER_TIME,
  MADE_BITANGENT,
  MAPS_ONE_OFF,
  BLACK_FACTIONS,
  OTHER_INSTANCE,
  RAIN_WITH_ANY_WEATHER,
  WHOLE_FAR_TREES,
  SKIN_DIELECTRIC,
  SKIN_LESS,
  GRASS_LEGACY,
  NO_SECOND_COLOUR,
  SECOND_AT_FIRST_UV,
  SECOND_BEHIND_SNOW,
  SECOND_BEHIND_FIRE,
  SECOND_SRGB,
  COUNT,
};
constexpr std::array<const char*, static_cast<size_t>(Fault::COUNT)> FAULT_NAMES = {
    "none", "no faction colours", "no decal", "no dirt", "no blood", "no fire", "no rain", "no snow", "reflectance 1", "F0 without the reflectance",
    "the other run's time", "a bitangent made of the other two", "the maps one off", "faction colours 0", "another instance's values",
    "rain with any weather", "far trees whole beside the camera", "skin of F0 0.04", "skin's colour x (1 - reflectance)", "Remix's pair on grass", "no second colour map",
    "the second colour map at the first UV", "the second colour map behind the snow", "the second colour map behind the fire", "the second colour map read as sRGB"};

// decode.hlsl's.
constexpr uint32_t MUTANT_BITANGENT = 1;
constexpr uint32_t MUTANT_REFLECTANCE = 2;
constexpr uint32_t MUTANT_F0 = 3;
constexpr uint32_t MUTANT_FIRE = 4;
constexpr uint32_t MUTANT_HALF_FIRE = 5;
constexpr uint32_t MUTANT_LEVELS = 6;
constexpr uint32_t MUTANT_MATTE = 7;
constexpr uint32_t MUTANT_MATTE_BY_F0 = 8;
constexpr uint32_t MUTANT_SKIN_DIELECTRIC = 9;
constexpr uint32_t MUTANT_SKIN_LESS = 10;
constexpr uint32_t MUTANT_GRASS_LEGACY = 11;
constexpr uint32_t MUTANT_SECOND_AT_FIRST_UV = 12;
constexpr uint32_t MUTANT_SECOND_LAST = 13;
constexpr uint32_t MUTANT_SECOND_SRGB = 14;
// Beside a map's number + 1: the game binds nothing to it, else it is not on the card; its texels are 0, whatever it is.
constexpr uint32_t MISSING_UNBOUND = 0x100;
constexpr uint32_t MISSING_ZERO = 0x200;

// Whether the writer has the part a fault takes, in this run.
static bool Applies(Fault fault, const Shader& shader, const Run& run) {
  const uint32_t kind = shader.form & MATERIAL_KIND;
  const auto has = [&](uint32_t layer) { return (shader.form & layer) != 0; };
  const bool object = kind == MATERIAL_KIND_RIGID || kind == MATERIAL_KIND_UNIT;
  const bool tree = kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF;
  const bool white = std::ranges::find(WHITE, shader.hash) != WHITE.end();
  const bool burns = has(MATERIAL_FIRE) || tree || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_ROPE;
  const bool lit = !has(MATERIAL_UNLIT);
  switch (fault) {
    case Fault::NO_FACTION:
    case Fault::BLACK_FACTIONS:  return has(MATERIAL_FACTION);
    case Fault::NO_DECAL:        return has(MATERIAL_DECAL);
    case Fault::NO_DIRT:         return has(MATERIAL_DIRT) || has(MATERIAL_TILED_DIRT);
    case Fault::NO_BLOOD:        return has(MATERIAL_BLOOD);
    case Fault::NO_FIRE:         return burns || kind == MATERIAL_KIND_BILLBOARD;
    case Fault::NO_RAIN:         return run.rain && (has(MATERIAL_RAIN) || tree);
    case Fault::NO_SNOW:         return run.snow == 1.f && run.snows_on_it && (has(MATERIAL_SNOW) || tree || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_BILLBOARD);
    case Fault::REFLECTANCE_ONE: return !white && kind != MATERIAL_KIND_GRASS;
    // (No specular colour, no difference.)
    case Fault::F0_WITHOUT_REFLECTANCE:
      return !white && lit && !has(MATERIAL_SKIN) && (object || tree || kind == MATERIAL_KIND_CLOTH || kind == MATERIAL_KIND_ROPE || kind == MATERIAL_KIND_IMPOSTER
                                                    || kind == MATERIAL_KIND_BILLBOARD || kind == MATERIAL_KIND_CAMPAIGN_TREE || has(MATERIAL_SYMBOL));
    case Fault::OTHER_TIME:      return burns || has(MATERIAL_WIND) || (run.rain && has(MATERIAL_RAIN) && !has(MATERIAL_TDD_WEATHER));
    case Fault::MADE_BITANGENT:  return lit && (object || tree || kind == MATERIAL_KIND_CAMPAIGN_TREE);
    case Fault::MAPS_ONE_OFF:    return true;
    case Fault::RAIN_WITH_ANY_WEATHER: return run.other_weather && (has(MATERIAL_RAIN) || tree);
    case Fault::WHOLE_FAR_TREES: return has(MATERIAL_CAMERA_CUT);
    case Fault::SKIN_DIELECTRIC:
    case Fault::SKIN_LESS:       return has(MATERIAL_SKIN);
    case Fault::GRASS_LEGACY:    return kind == MATERIAL_KIND_GRASS;
    case Fault::NO_SECOND_COLOUR:
    case Fault::SECOND_AT_FIRST_UV:
    case Fault::SECOND_SRGB:     return has(MATERIAL_SECOND_COLOUR);
    case Fault::SECOND_BEHIND_SNOW: return has(MATERIAL_SECOND_COLOUR) && run.snow == 1.f && run.snows_on_it;
    case Fault::SECOND_BEHIND_FIRE: return has(MATERIAL_SECOND_COLOUR) && has(MATERIAL_FIRE) && run.snow == 0.f && run.burn != 0.f;
    // (The unlit limbs and the texture-less plants, cloth, sails and imposters read none.)
    case Fault::OTHER_INSTANCE:  return lit && (object || tree || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_ROPE || kind == MATERIAL_KIND_BILLBOARD
                                               || kind == MATERIAL_KIND_BLEND || kind == MATERIAL_KIND_CAMPAIGN_TREE);
    default:                     return false;
  }
}

static Parameters Faulty(Fault fault, const Shader& shader, Parameters parameters, const Case& other) {
  const uint32_t kind = shader.form & MATERIAL_KIND;
  switch (fault) {
    case Fault::NO_FACTION:  parameters.form &= ~MATERIAL_FACTION; break;
    case Fault::NO_DECAL:    parameters.form &= ~MATERIAL_DECAL; break;
    case Fault::NO_DIRT:     parameters.form &= ~(MATERIAL_DIRT | MATERIAL_TILED_DIRT); break;
    case Fault::NO_BLOOD:    parameters.form &= ~MATERIAL_BLOOD; break;
    case Fault::NO_FIRE:
      if ((shader.form & MATERIAL_FIRE) != 0) {
        parameters.form &= ~(MATERIAL_FIRE | MATERIAL_WIND);
      } else {
        parameters.instance[kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF ? 2 : kind == MATERIAL_KIND_BILLBOARD ? 3 : 0] = 0;
      }
      break;
    case Fault::NO_RAIN:                parameters.rain = 0; break;
    case Fault::RAIN_WITH_ANY_WEATHER:  parameters.rain = 1; break;
    case Fault::WHOLE_FAR_TREES:        parameters.tree_end = 0; break;
    case Fault::NO_SNOW:                parameters.snow = 0; break;
    case Fault::REFLECTANCE_ONE:        parameters.mutant = MUTANT_REFLECTANCE; break;
    case Fault::F0_WITHOUT_REFLECTANCE: parameters.mutant = MUTANT_F0; break;
    case Fault::SKIN_DIELECTRIC:        parameters.mutant = MUTANT_SKIN_DIELECTRIC; break;
    case Fault::SKIN_LESS:              parameters.mutant = MUTANT_SKIN_LESS; break;
    case Fault::GRASS_LEGACY:           parameters.mutant = MUTANT_GRASS_LEGACY; break;
    case Fault::OTHER_TIME:             parameters.time = (parameters.time == EARLY ? LATE : EARLY); break;
    case Fault::MADE_BITANGENT:         parameters.mutant = MUTANT_BITANGENT; break;
    case Fault::MAPS_ONE_OFF:           parameters.map_shift = 1; break;
    case Fault::BLACK_FACTIONS:         parameters.faction = {}; break;
    case Fault::OTHER_INSTANCE:         parameters.instance = other.instance; break;
    case Fault::NO_SECOND_COLOUR:       parameters.form &= ~MATERIAL_SECOND_COLOUR; break;
    case Fault::SECOND_AT_FIRST_UV:     parameters.mutant = MUTANT_SECOND_AT_FIRST_UV; break;
    case Fault::SECOND_BEHIND_SNOW:
    case Fault::SECOND_BEHIND_FIRE:     parameters.mutant = MUTANT_SECOND_LAST; break;
    case Fault::SECOND_SRGB:            parameters.mutant = MUTANT_SECOND_SRGB; break;
    default: break;
  }
  return parameters;
}

// D6. A decode of MUTANT_FIRE (MUTANT_HALF_FIRE: the control) against the glow, the fire map's place and the instance's words.
struct Hidden {
  size_t glowing = 0;
  float glow = 0;
  float place = 0;
  float words = 0;
};
static Hidden CompareHidden(const Shader& shader, const Parameters& parameters, const std::vector<Result>& results) {
  const bool rigid = (shader.form & MATERIAL_KIND) == MATERIAL_KIND_RIGID;
  const bool shows_maps = parameters.untextured == 0 || (shader.form & MATERIAL_UNLIT) != 0;
  Hidden hidden;
  for (const Result& result : results) {
    if (result.normal[2] != 0 && result.colour[2] == 0) {
      const float off = std::abs(result.colour[0] - result.colour[1]);
      hidden.glow = (off <= hidden.glow ? hidden.glow : off);
      hidden.glowing += (result.colour[0] > 0.01f ? 1 : 0);
    }
    hidden.place = std::max(hidden.place, result.normal[0]);
    const bool dissolves = rigid && parameters.dissolves != 0 && shows_maps;
    hidden.words = std::max(hidden.words, std::abs(result.alpha - (dissolves ? 1.f : 0.f)));
    if (dissolves) hidden.words = std::max(hidden.words, std::abs(result.normal[1] - (std::floor(static_cast<float>(Number(parameters.instance[3]))) * 0.001f)));
  }
  return hidden;
}
// The run's parameters without weather and the campaign's colours.
static Parameters HiddenParameters(const Shader& shader, Parameters parameters, uint32_t mutant) {
  const bool unit = (shader.form & MATERIAL_KIND) == MATERIAL_KIND_UNIT;
  parameters.mutant = mutant;
  parameters.rain = 0;
  parameters.snow = 0;
  if (unit) {
    for (const size_t word : {4, 5, 7}) parameters.instance[word] = 0;
  } else if ((shader.form & MATERIAL_KIND) == MATERIAL_KIND_RIGID) {
    for (const size_t word : {9, 10}) parameters.instance[word] = 0;
  }
  return parameters;
}

// D7. The maps whose layer is out when they are not there, and the layer. (Not a unit's skin's faction mask: it has a fourth colour
// over it.)
constexpr std::array<std::pair<uint32_t, uint32_t>, 8> LAYER_MAPS = {{{MATERIAL_MAP_COLOUR_MASK, MATERIAL_FACTION}, {MATERIAL_MAP_DECAL_MASK, MATERIAL_DECAL},
                                                                      {MATERIAL_MAP_DECAL_DIFFUSE, MATERIAL_DECAL}, {MATERIAL_MAP_DECAL_DIFFUSES, MATERIAL_DECAL},
                                                                      {MATERIAL_MAP_DIRT, MATERIAL_DIRT}, {MATERIAL_MAP_DIRT_MASK, MATERIAL_DIRT},
                                                                      {MATERIAL_MAP_BLOOD, MATERIAL_BLOOD}, {MATERIAL_MAP_SECOND_COLOUR, MATERIAL_SECOND_COLOUR}}};
// The largest difference of two decodes in what the lights read.
static float Apart(const std::vector<Result>& a, const std::vector<Result>& b) {
  float largest = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    const float off = std::max({Largest(a[i].colour, b[i].colour), Largest(a[i].specular, b[i].specular), Largest(a[i].normal, b[i].normal), std::abs(a[i].gloss - b[i].gloss),
                                std::abs(a[i].reflectance - b[i].reflectance)});
    largest = (off <= largest ? largest : off);
  }
  return largest;
}

// L3. The game's sampler as a capture finds it at a draw: its description.
static void CheckAddresses(ID3D11Device* device, ID3D11DeviceContext* context, const std::vector<uint8_t>& code) {
  constexpr UINT SIDE = 8;
  constexpr std::array<const char*, 4> MODES = {"wrap", "mirror", "clamp", "border"};
  std::mt19937 rng(3);
  std::vector<uint32_t> texels(size_t{SIDE} * SIDE);
  for (uint32_t& texel : texels) texel = static_cast<uint32_t>(rng());
  const D3D11_TEXTURE2D_DESC texture_desc = {SIDE, SIDE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA texture_init = {texels.data(), SIDE * 4, 0};
  const D3D11_BUFFER_DESC results_desc = {truth::TEXELS * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
  const D3D11_BUFFER_DESC staging_desc = {truth::TEXELS * 16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  const D3D11_BUFFER_DESC parameters_desc = {16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  ComPtr<ID3D11ComputeShader> kernel;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11Texture2D> layers;
  ComPtr<ID3D11ShaderResourceView> layers_view;
  ComPtr<ID3D11Buffer> results;
  ComPtr<ID3D11UnorderedAccessView> results_view;
  ComPtr<ID3D11Buffer> staging;
  ComPtr<ID3D11Buffer> parameters;
  device->CreateComputeShader(code.data(), code.size(), nullptr, kernel.GetAddressOf());
  device->CreateTexture2D(&texture_desc, &texture_init, texture.GetAddressOf());
  device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
  constexpr std::array<uint32_t, 5> LAYERS = {0, 1, 2, 3, 4};  // each its own number
  const D3D11_TEXTURE2D_DESC layers_desc = {1, 1, 1, static_cast<UINT>(LAYERS.size()), DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  std::array<D3D11_SUBRESOURCE_DATA, LAYERS.size()> layers_init = {};
  for (size_t i = 0; i < LAYERS.size(); ++i) layers_init[i] = {&LAYERS[i], 4, 0};
  device->CreateTexture2D(&layers_desc, layers_init.data(), layers.GetAddressOf());
  device->CreateShaderResourceView(layers.Get(), nullptr, layers_view.GetAddressOf());
  device->CreateBuffer(&results_desc, nullptr, results.GetAddressOf());
  device->CreateUnorderedAccessView(results.Get(), nullptr, results_view.GetAddressOf());
  device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
  device->CreateBuffer(&parameters_desc, nullptr, parameters.GetAddressOf());
  const auto sampler = [&](uint32_t u, uint32_t v) {
    const std::array<float, 4> border = {};
    const CD3D11_SAMPLER_DESC desc(D3D11_FILTER_MIN_MAG_MIP_LINEAR, static_cast<D3D11_TEXTURE_ADDRESS_MODE>(u), static_cast<D3D11_TEXTURE_ADDRESS_MODE>(v), D3D11_TEXTURE_ADDRESS_WRAP, 0, 1,
                                   D3D11_COMPARISON_NEVER, border.data(), 0, D3D11_FLOAT32_MAX);
    ComPtr<ID3D11SamplerState> made;
    device->CreateSamplerState(&desc, made.GetAddressOf());
    return made;
  };
  // The helper's samplers: U by the number's low two bits, V by its high two.
  std::array<ComPtr<ID3D11SamplerState>, MATERIAL_SAMPLERS> owned;
  std::array<ID3D11SamplerState*, MATERIAL_SAMPLERS> samplers = {};
  for (uint32_t i = 0; i < MATERIAL_SAMPLERS; ++i) {
    owned[i] = sampler((i & 3) + 1, (i >> 2) + 1);
    samplers[i] = owned[i].Get();
  }
  context->ClearState();
  context->CSSetShader(kernel.Get(), nullptr, 0);
  const std::array<ID3D11ShaderResourceView*, 2> views = {view.Get(), layers_view.Get()};
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->CSSetConstantBuffers(0, 1, parameters.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, results_view.GetAddressOf(), nullptr);
  const auto read = [&](uint32_t word, ID3D11SamplerState* game, uint32_t array = 0) {
    context->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    if (game != nullptr) context->CSSetSamplers(0, 1, &game);
    const std::array<uint32_t, 4> values = {word, game != nullptr ? 1u : 0u, array, 0};
    context->UpdateSubresource(parameters.Get(), 0, nullptr, values.data(), 0, 0);
    context->Dispatch(truth::SIDE / 8, truth::SIDE / 8, 1);
    context->CopyResource(staging.Get(), results.Get());
    std::vector<Floats> texels_read(truth::TEXELS);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(texels_read.data(), mapped.pData, texels_read.size() * sizeof(Floats));
      context->Unmap(staging.Get(), 0);
    }
    return texels_read;
  };
  const auto apart = [](const std::vector<Floats>& a, const std::vector<Floats>& b) {
    float largest = 0;
    for (size_t i = 0; i < a.size(); ++i) {
      for (size_t c = 0; c < 4; ++c) largest = std::max(largest, std::abs(a[i][c] - b[i][c]));
    }
    return largest;
  };
  constexpr float BAR = 1.f / 255.f;
  float worst = 0;
  float wrapped = 1;  // the least that a clamped texture read with wrap is off
  float swapped = 1;
  std::string which;
  for (uint32_t u = 1; u <= 4; ++u) {
    for (uint32_t v = 1; v <= 4; ++v) {
      const auto made = sampler(u, v);
      D3D11_SAMPLER_DESC found = {};
      made->GetDesc(&found);
      const auto game = read(0, made.Get());
      const float off = apart(game, read(material::PackMaterialTexture(77, found.AddressU, found.AddressV, 1), nullptr));
      worst = std::max(worst, off);
      if (off > BAR) which += std::format(" {}-{}", MODES[u - 1], MODES[v - 1]);
      if (u == D3D11_TEXTURE_ADDRESS_CLAMP || v == D3D11_TEXTURE_ADDRESS_CLAMP) {
        wrapped = std::min(wrapped, apart(game, read(material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 1), nullptr)));
      }
      if (u != v) swapped = std::min(swapped, apart(game, read(material::PackMaterialTexture(77, found.AddressV, found.AddressU, 1), nullptr)));
    }
  }
  Check(worst <= BAR && kernel && view && results_view, std::format("L3 16 pairs of address modes against the game's own sampler: {:.4f} off at most{}", worst, which));
  Check(wrapped > BAR, std::format("L3 control, a clamped texture read with wrap: {:.2f} off at least", wrapped));
  Check(swapped > BAR, std::format("L3 control, U and V the other way round: {:.2f} off at least", swapped));
  // x: the layer that the game's array is read at, y: MaterialTexture's, z: without its limit; w: of the two numbers that are none.
  size_t other_layers = 0;
  size_t past = 0;
  for (const Floats& slice : read(material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, static_cast<uint32_t>(LAYERS.size())), nullptr, 1)) {
    other_layers += (slice[0] != slice[1] || slice[3] != 0 ? 1 : 0);
    past += (slice[0] != slice[2] ? 1 : 0);
  }
  constexpr uint32_t CLAMPED = material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 1);
  constexpr bool CLAMPS = material::PackMaterialTexture(77, 0, 0, 1) == CLAMPED && material::PackMaterialTexture(77, D3D11_TEXTURE_ADDRESS_MIRROR_ONCE, D3D11_TEXTURE_ADDRESS_MIRROR_ONCE, 1) == CLAMPED;
  Check(other_layers == 0 && CLAMPS && layers_view, std::format("L3 {} slices of an array of {}: another layer than D3D11's {} times; no sampler clamps", truth::TEXELS, LAYERS.size(), other_layers));
  Check(past > 0, std::format("L3 control, the slice without the array's limit: another layer {} times", past));
}

int main(int argc, char** argv) {
  if (argc < 6) return 2;
  const std::filesystem::path packs = argv[1];
  const std::filesystem::path dump = argv[2];
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const auto adapter = tw_test::Adapter();
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                  context.GetAddressOf()))) {
    std::printf("FAIL no device\n");
    return 1;
  }
  Bench bench(device.Get(), context.Get(), Load(argv[3]));
  if (!bench.Made()) {
    std::printf("FAIL the kernel or its buffers\n");
    return 1;
  }
  // (One writer alone, by its hash: for a look at its differences.)
  const uint32_t only = (argc > 6 ? static_cast<uint32_t>(std::strtoul(argv[6], nullptr, 16)) : 0);
  std::array<ComPtr<ID3D11ComputeShader>, 2> pair;  // B1
  if (argc > 8) {
    for (size_t i = 0; i < pair.size(); ++i) {
      const auto kernel = Load(argv[7 + i]);
      if (FAILED(device->CreateComputeShader(kernel.data(), kernel.size(), nullptr, pair[i].GetAddressOf()))) {
        std::printf("FAIL the pair's kernels\n");
        return 1;
      }
    }
  }
  ComPtr<ID3D11ComputeShader> early;  // D10
  if (const auto kernel = Load(argv[5]); FAILED(device->CreateComputeShader(kernel.data(), kernel.size(), nullptr, early.GetAddressOf()))) {
    std::printf("FAIL the kernel with the factor before the snow\n");
    return 1;
  }
  size_t shrouded = 0;
  size_t shroud_wrong = 0;
  size_t shroud_unlike = 0;  // writers whose bit and whose map do not go together
  std::array<size_t, 6> shroud_texels = {};  // in the world, then in the ramp at x0, z0, x1, z1, then outside
  constexpr std::array<const char*, 4> SHROUD_CONTROLS = {"without the bit", "without the inset", "a map that wraps", "the factor before the snow"};
  std::array<size_t, SHROUD_CONTROLS.size()> shroud_tried = {};
  std::array<size_t, SHROUD_CONTROLS.size()> shroud_caught = {};
  size_t pair_cases = 0;
  size_t pair_apart = 0;
  size_t fire_reads = 0;  // B3: right numbers of reads
  size_t fire_reads_wrong = 0;
  const ULONGLONG start = GetTickCount64();
  size_t compared = 0;
  size_t floor = 0;
  size_t second_writers = 0;  // that read a second colour map
  size_t second_wrong = 0;    // and those whose form says otherwise
  size_t failed_bind = 0;
  size_t wrong_writers = 0;
  size_t cut_writers = 0;
  size_t uncut_writers = 0;  // that can cut, but the game never did
  size_t loose_writers = 0;  // more left out than LEFT_OUT
  size_t metal_writers = 0;
  size_t empty_writers = 0;
  size_t fires = 0;
  Hidden hidden;
  float least_control = 1e9f;
  size_t left_layers = 0;  // D7
  float layer_off = 0;
  float least_tilt = 1e9f;
  size_t kept_grass = 0;
  size_t control_grass = 0;
  double level_reads = 0;  // D8
  float level_off = 0;
  size_t scaled_writers = 0;
  size_t unscaled_reads = 0;  // of them, with no map that is off by the first UV's level
  double most_left_out = 0;
  std::array<size_t, static_cast<size_t>(Fault::COUNT)> tried = {};
  std::array<std::vector<uint32_t>, static_cast<size_t>(Fault::COUNT)> missed;
  Matte matte;  // D4b
  size_t matte_writers = 0;
  size_t matte_wrong = 0;
  size_t matte_tried = 0;
  size_t matte_caught = 0;
  float laid_off = 0;  // D9, and its three controls' largest
  std::array<float, 3> laid_controls = {};
  size_t laid_texels = 0;
  std::map<uint32_t, Differences> kinds;
  std::map<uint32_t, size_t> printed;  // by form
  for (const auto& [hash, form] : material::WRITER_FORMS) {
    if ((form & MATERIAL_KIND) == MATERIAL_KIND_FLOOR) {
      ++floor;
      continue;
    }
    if (only != 0 && hash != only) continue;
    if ((form & MATERIAL_KIND) == MATERIAL_KIND_ROCK) continue;  // no G-buffer but a part of the ground's sums: tw_placed_materials, cell rock
    std::vector<uint8_t> code;
    for (const char* model : {"4_0", "4_1", "5_0"}) {
      const std::string name = std::format("0x{:08X}.ps_{}.cso", hash, model);
      for (const auto& folder : {dump, packs / "twattila" / "cso", packs / "twattila_tdd" / "cso"}) {
        if (code.empty() && std::filesystem::exists(folder / name)) code = Load(folder / name);
      }
    }
    Shader shader;
    std::string error;
    if (code.empty() || !bench.Bind(hash, form, code, &shader, &error)) {
      ++failed_bind;
      std::printf("  0x%08X not drawn: %s\n", hash, error.c_str());
      continue;
    }
    ++compared;
    const bool reads_second = twattila::dxbc::ReadReflection(code)->FindBinding("s_ambient_map", twattila::dxbc::Reflection::KIND_TEXTURE) != nullptr;
    second_writers += (reads_second ? 1 : 0);
    second_wrong += (reads_second != ((form & MATERIAL_SECOND_COLOUR) != 0) ? 1 : 0);
    shader.cut_before = std::ranges::find(CUT_BEFORE, hash, &std::pair<uint32_t, uint32_t>::first) != CUT_BEFORE.end();
    float first_level_off = 0;
    Matte own_matte;
    size_t matte_control = 0;
    Differences all;
    std::array<bool, static_cast<size_t>(Fault::COUNT)> applied = {};
    std::array<bool, static_cast<size_t>(Fault::COUNT)> caught = {};
    std::string line;
    for (size_t r = 0; r < RUNS.size(); ++r) {
      Run run = RUNS[r];
      run.tinted = static_cast<uint32_t>(r % 4);
      std::mt19937 rng((static_cast<uint32_t>(r + 1) * 7919u) ^ hash);
      const Case made = MakeCase(shader.layout, run, &rng);
      const auto constants = Bench::MakeConstants(shader, run, made, &rng);
      const Parameters parameters = Bench::MakeParameters(shader, made, constants);
      std::array<Floats, 96> values = {};
      if (!Bench::MakeValues(shader, made, parameters, &values, &error)) {
        ++failed_bind;
        std::printf("  0x%08X reads inputs without words:%s\n", hash, error.c_str());
        break;
      }
      bench.BindTerrain(shader, made);
      bench.DrawTruth(0, values, shader, constants, 0, 0);
      for (uint32_t i = 0; i < MOVED; ++i) bench.DrawTruth(i + 1, values, shader, constants, (i & 1) == 0 ? 1 : -1, i / 2);
      if (pair[0]) {
        const auto before = bench.Decode(parameters, pair[0].Get());
        const auto after = bench.Decode(parameters, pair[1].Get());
        bool same = true;
        for (size_t i = 0; i < before.size(); ++i) {
          Result a = before[i];
          Result b = after[i];
          same = same && Largest(a.normal, b.normal) <= 1e-6f;
          a.normal = {};
          b.normal = {};
          same = same && std::memcmp(&a, &b, sizeof(a)) == 0;
        }
        ++pair_cases;
        if (!same && ++pair_apart <= 12) std::printf("  0x%08X form %06X run %zu: the two trees apart\n", hash, form, r);
        if (hash == 0x066ED02C && run.burn >= 0 && run.burn != 0.019f) {
          Parameters levels = parameters;
          levels.mutant = MUTANT_LEVELS;
          const float asked = (run.burn == 0 ? 5.f : 7.f);
          for (const Result& result : bench.Decode(levels, pair[1].Get())) {
            if (result.alpha >= 1e8f) continue;
            ++fire_reads;
            fire_reads_wrong += (result.normal[0] == asked ? 0 : 1);
          }
          if (run.burn == 0) {
            for (const Result& result : bench.Decode(levels, pair[0].Get())) fire_reads_wrong += (result.normal[0] == 7.f ? 0 : 1);
          }
        }
      }
      const auto results = bench.Decode(parameters);
      const auto truth = bench.ReadTruth(0, shader.skin);
      std::array<std::vector<Truth>, MOVED> moved;
      for (size_t i = 0; i < MOVED; ++i) moved[i] = bench.ReadTruth(i + 1, shader.skin);
      const auto left_out = LeftOut(shader, truth, moved);
      const Differences differences = Compare(shader, truth, left_out, results);
      all.Add(differences);
      Parameters unified = parameters;
      unified.mutant = MUTANT_MATTE;
      const Matte kept_light = CompareMatte(shader, truth, left_out, bench.Decode(unified));
      own_matte = {own_matte.texels + kept_light.texels, own_matte.wrong + kept_light.wrong, own_matte.telling + kept_light.telling, std::max(own_matte.worst, kept_light.worst)};
      unified.mutant = MUTANT_MATTE_BY_F0;
      matte_control += CompareMatte(shader, truth, left_out, bench.Decode(unified)).wrong;
      if (differences.wrong != 0 || differences.cut_wrong != 0) {
        line += std::format(" run {}: {} of {}, {} cuts, off {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.1f};", r, differences.wrong, differences.texels, differences.cut_wrong,
                            differences.worst[0], differences.worst[1], differences.worst[2], differences.worst[3], differences.worst[4], differences.worst[5]);
      }
      if (only != 0) {
        for (size_t i = 0, shown = 0; i < truth.size() && shown < 4; ++i) {
          const Differences one = Compare(shader, {truth[i]}, {left_out[i]}, {results[i]});
          if (one.wrong + one.cut_wrong == 0) continue;
          ++shown;
          const Truth& a = truth[i];
          const Result& b = results[i];
          std::printf("  run %zu texel %zu written %d\n    game colour %.4f %.4f %.4f spec %.4f %.4f %.4f refl %.4f gloss %.4f normal %.3f %.3f %.3f\n"
                      "    ours colour %.4f %.4f %.4f spec %.4f %.4f %.4f refl %.4f gloss %.4f normal %.3f %.3f %.3f alpha %.4f\n",
                      r, i, a.written ? 1 : 0, a.colour[0], a.colour[1], a.colour[2], a.specular[0], a.specular[1], a.specular[2], a.reflectance, a.gloss, a.normal[0],
                      a.normal[1], a.normal[2], b.colour[0], b.colour[1], b.colour[2], b.specular[0], b.specular[1], b.specular[2], b.reflectance, b.gloss, b.normal[0],
                      b.normal[1], b.normal[2], b.alpha);
        }
      }
      const Hidden shown = CompareHidden(shader, parameters, bench.Decode(HiddenParameters(shader, parameters, MUTANT_FIRE)));
      hidden = {hidden.glowing + shown.glowing, std::max(hidden.glow, shown.glow), std::max(hidden.place, shown.place), std::max(hidden.words, shown.words)};
      if (r == 0 && shown.glowing > 0) {
        ++fires;
        least_control = std::min(least_control, CompareHidden(shader, parameters, bench.Decode(HiddenParameters(shader, parameters, MUTANT_HALF_FIRE))).glow);
      }
      for (const auto& [map, layer] : LAYER_MAPS) {
        const bool fourth = map == MATERIAL_MAP_COLOUR_MASK && (form & MATERIAL_BODY) != 0;
        if (r != 0 || (form & layer) == 0 || fourth || shader.map.Slot(static_cast<material::Role>(map)) == material::NO_SLOT) continue;
        Parameters other = parameters;
        // (Burning cloth: the dirt's layer makes the map's normal a unit one before the wind's is added to it. The same without dirt
        // is the game's picture where the mask is 0.)
        if (map == MATERIAL_MAP_DIRT && (form & MATERIAL_WIND) != 0) {
          other.missing = (MATERIAL_MAP_DIRT_MASK + 1) | MISSING_ZERO;
        } else if (map != MATERIAL_MAP_DIRT_MASK || (form & MATERIAL_WIND) == 0) {
          other.form &= ~layer;
        } else {
          continue;
        }
        const auto without = bench.Decode(other);
        other = parameters;
        other.missing = map + 1;
        const float off = Apart(bench.Decode(other), without);
        ++left_layers;
        layer_off = std::max(layer_off, off);
        if (off > LAYER_BAR && printed[form]++ < 2) std::printf("  0x%08X without its map %u: %.4f off the form without the layer\n", hash, map, off);
        if (map != MATERIAL_MAP_DIRT) continue;
        other.missing |= MISSING_ZERO;
        const auto tilted = bench.Decode(other);
        float most = 0;
        for (size_t i = 0; i < tilted.size(); ++i) most = std::max(most, Degrees(tilted[i].normal, without[i].normal));
        least_tilt = std::min(least_tilt, most);
      }
      if ((form & MATERIAL_KIND) == MATERIAL_KIND_GRASS && run.snow == 0.f) {
        Parameters laid = parameters;
        if (const auto alpha = shader.variables.find("g_alpha"); alpha != shader.variables.end()) std::memcpy(laid.grass_alpha.data(), &constants[alpha->second.slot][alpha->second.offset / 4], 8);
        const auto decoded = [&](std::array<float, 2> alpha, float fade) {
          Parameters other = laid;
          other.grass_alpha = alpha;
          other.grass_fade = fade;
          return bench.Decode(other);
        };
        const auto ground = decoded({}, 0.f);
        const auto once = decoded(laid.grass_alpha, 0.f);
        const auto twice = decoded(laid.grass_alpha, -0.5f);
        for (size_t i = 0; i < truth.size(); ++i) {
          const double u = (static_cast<double>(i % truth::SIDE) + 0.5) / 128;
          const double v = (static_cast<double>(i / truth::SIDE) + 0.5) / 128;
          double square = 0;
          for (size_t axis = 0; axis < 3; ++axis) square += std::pow(((1 - u - v) * made.places[0][axis]) + (u * made.places[1][axis]) + (v * made.places[2][axis]) - made.camera[axis], 2);
          const double distance = std::sqrt(square);
          if (!truth[i].written || left_out[i] != 0 || distance > 95) continue;
          ++laid_texels;
          const float weight = truth[i].reflectance;  // the second target's alpha
          const auto far_weight = static_cast<float>(weight * (1 - (distance * 0.005)) / (1 - (distance * 0.01)));
          const auto over = [&](float share, bool roots) {
            std::array<float, 3> colour = {};
            for (size_t c = 0; c < 3; ++c) {
              const float below = ground[i].colour[c];
              const float above = std::min(truth[i].colour[c], 1.f);
              const float root = std::lerp(std::sqrt(below), std::sqrt(above), share);
              colour[c] = roots ? root * root : std::lerp(below, above, share);
            }
            return colour;
          };
          laid_off = std::max({laid_off, Largest(once[i].colour, over(weight, true)), Largest(twice[i].colour, over(far_weight, true))});
          laid_controls[0] = std::max(laid_controls[0], Largest(once[i].colour, over(weight, false)));
          laid_controls[1] = std::max(laid_controls[1], Largest(once[i].colour, over(far_weight, true)));
          laid_controls[2] = std::max(laid_controls[2], Largest(ground[i].colour, over(weight, true)));
        }
      }
      if ((form & MATERIAL_KIND) == MATERIAL_KIND_GRASS && shader.cut_before) {
        const auto kept = [&](uint32_t missing) {
          Parameters other = parameters;
          other.missing = missing;
          other.instance[0] = 0;  // not burning: fire fills the pattern
          const auto grass = bench.Decode(other);
          return static_cast<size_t>(std::ranges::count_if(grass, [](const Result& result) { return result.alpha >= result.cut_off; }));
        };
        kept_grass += kept((MATERIAL_MAP_DISSOLVE + 1) | MISSING_UNBOUND);
        control_grass += kept((MATERIAL_MAP_DISSOLVE + 1) | MISSING_ZERO);
      }
      Parameters stepped = parameters;
      stepped.mutant = MUTANT_LEVELS;
      for (const Result& result : bench.Decode(stepped)) {
        level_reads += result.colour[2];
        if (!(result.colour[0] <= LEVEL_BAR) && printed[form]++ < 2) std::printf("  0x%08X run %zu: map %.0f is read %.2f levels off\n", hash, r, result.alpha, result.colour[0]);
        level_off = (result.colour[0] <= level_off ? level_off : result.colour[0]);
        first_level_off = std::max(first_level_off, result.colour[1]);
      }
      std::mt19937 other_rng((static_cast<uint32_t>(r + 1) * 104729u) ^ hash);
      Run other_run = RUNS[(r + 1) % RUNS.size()];
      other_run.highlight = (run.highlight == 0 ? 0.3f : 0.f);
      const Case other = MakeCase(shader.layout, other_run, &other_rng);
      for (size_t f = 1; f < caught.size(); ++f) {
        const auto fault = static_cast<Fault>(f);
        if (caught[f] || !Applies(fault, shader, run)) continue;
        applied[f] = true;
        const Differences faulty = Compare(shader, truth, left_out, bench.Decode(Faulty(fault, shader, parameters, other)));
        const bool by_surface = fault == Fault::SKIN_DIELECTRIC || fault == Fault::SKIN_LESS || fault == Fault::GRASS_LEGACY;
        caught[f] = (by_surface ? faulty.worst_metal > SURFACE_BAR : double(faulty.wrong + faulty.cut_wrong) > LEFT_OUT * double(truth::TEXELS));
      }
    }
    const bool has_shroud = shader.shroud_texture < D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
    if (has_shroud != ((form & MATERIAL_SHROUD) != 0)) {
      ++shroud_unlike;
      std::printf("  0x%08X form %06X: %s\n", hash, form, has_shroud ? "reads s_shroud, without MATERIAL_SHROUD" : "MATERIAL_SHROUD, without s_shroud");
    }
    if (has_shroud) {
      ++shrouded;
      Differences foggy;
      std::array<size_t, SHROUD_CONTROLS.size()> off = {};
      const bool snows = (form & MATERIAL_SNOW) != 0;
      for (size_t r = 0; r < RUNS.size(); ++r) {
        Run run = RUNS[r];
        run.shroud = 1 + static_cast<uint32_t>((r / 2) % 2);
        std::mt19937 rng((static_cast<uint32_t>(r + 1) * 15485863u) ^ hash);
        const Case made = MakeCase(shader.layout, run, &rng);
        const auto constants = Bench::MakeConstants(shader, run, made, &rng);
        const Parameters parameters = Bench::MakeParameters(shader, made, constants);
        std::array<Floats, 96> values = {};
        if (!Bench::MakeValues(shader, made, parameters, &values, &error)) break;  // (told above)
        bench.BindShroud(shader, run.shroud);
        bench.DrawTruth(0, values, shader, constants, 0, 0);
        for (uint32_t i = 0; i < MOVED; ++i) bench.DrawTruth(i + 1, values, shader, constants, (i & 1) == 0 ? 1 : -1, i / 2);
        const auto truth = bench.ReadTruth(0, shader.skin);
        std::array<std::vector<Truth>, MOVED> moved;
        for (size_t i = 0; i < MOVED; ++i) moved[i] = bench.ReadTruth(i + 1, shader.skin);
        const auto left_out = LeftOut(shader, truth, moved);
        const Differences differences = Compare(shader, truth, left_out, bench.Decode(parameters));
        foggy.Add(differences);
        if (differences.wrong != 0 && shroud_wrong < 4) {
          std::printf("  0x%08X run %zu in the fog of war: %zu of %zu texels, colour %.3f off\n", hash, r, differences.wrong, differences.texels, differences.worst[0]);
        }
        for (size_t i = 0; i < truth.size(); ++i) {
          if (!truth[i].written || left_out[i] != 0) continue;
          const double u = (static_cast<double>(i % truth::SIDE) + 0.5) / 128;
          const double v = (static_cast<double>(i / truth::SIDE) + 0.5) / 128;
          size_t where = 0;
          for (size_t axis = 0; axis < 2; ++axis) {
            const size_t of = axis * 2;
            const double place = ((1 - u - v) * made.places[0][of]) + (u * made.places[1][of]) + (v * made.places[2][of]);
            const double inset = parameters.shroud_inset[axis];
            const double at = ((place - parameters.shroud_bounds[axis]) / (parameters.shroud_bounds[axis + 2] - parameters.shroud_bounds[axis]) * (1 - (2 * inset))) + inset;
            if (at <= -0.01 || at >= 1.01) {
              where = 5;
            } else if ((at < 0 || at > 1) && where == 0) {
              where = 1 + axis + (at > 1 ? 2 : 0);
            }
          }
          ++shroud_texels[where];
        }
        for (size_t control = 0; control < off.size(); ++control) {
          Parameters other = parameters;
          switch (control) {
            case 0:  other.form &= ~MATERIAL_SHROUD; break;
            case 1:  other.shroud_inset = {}; break;
            case 2:  other.shroud_wraps = 1; break;
            default: break;
          }
          off[control] += Compare(shader, truth, left_out, bench.Decode(other, control == 3 ? early.Get() : nullptr)).wrong;
        }
      }
      shroud_wrong += (foggy.wrong != 0 || foggy.cut_wrong != 0 || foggy.texels == 0 || double(foggy.left_out) > LEFT_OUT * double(RUNS.size() * truth::TEXELS) ? 1 : 0);
      for (size_t control = 0; control < off.size(); ++control) {
        if (control == 3 && !snows) continue;
        ++shroud_tried[control];
        shroud_caught[control] += (off[control] != 0 ? 1 : 0);
      }
    }
    for (size_t f = 1; f < caught.size(); ++f) {
      tried[f] += (applied[f] ? 1 : 0);
      if (applied[f] && !caught[f]) missed[f].push_back(hash);
    }
    kinds[form & MATERIAL_KIND].Add(all);
    matte = {matte.texels + own_matte.texels, matte.wrong + own_matte.wrong, matte.telling + own_matte.telling, std::max(matte.worst, own_matte.worst)};
    matte_writers += (own_matte.texels != 0 ? 1 : 0);
    matte_wrong += (own_matte.wrong != 0 ? 1 : 0);
    if (own_matte.wrong != 0 && printed[form]++ < 2) std::printf("  0x%08X form %06X: the matte light of %zu texels, %.4f off at most\n", hash, form, own_matte.wrong, own_matte.worst);
    if (double(own_matte.telling) > LEFT_OUT * double(truth::TEXELS)) {
      ++matte_tried;
      matte_caught += (matte_control != 0 ? 1 : 0);
    }
    const double left_out = double(all.left_out) / double(RUNS.size() * truth::TEXELS);
    most_left_out = std::max(most_left_out, left_out);
    wrong_writers += (all.wrong != 0 ? 1 : 0);
    cut_writers += (all.cut_wrong != 0 ? 1 : 0);
    if ((form & MATERIAL_CUTS) != 0 && shader.covers == 0 && !shader.cut_before && all.cut == 0) {
      ++uncut_writers;
      std::printf("  0x%08X never cut by the game\n", hash);
    }
    const uint32_t kind = form & MATERIAL_KIND;
    const bool scaled = (form & (MATERIAL_DECAL | MATERIAL_DIRT | MATERIAL_TILED_DIRT | MATERIAL_BLOOD | MATERIAL_FIRE | MATERIAL_SNOW)) != 0 || kind == MATERIAL_KIND_BRANCH
                        || kind == MATERIAL_KIND_LEAF || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_SAIL || kind == MATERIAL_KIND_ROPE
                        || kind == MATERIAL_KIND_BILLBOARD || kind == MATERIAL_KIND_CAMPAIGN_TREE;
    scaled_writers += (scaled ? 1 : 0);
    unscaled_reads += (scaled && first_level_off <= LEVEL_BAR ? 1 : 0);
    loose_writers += (left_out > LEFT_OUT ? 1 : 0);
    metal_writers += (all.worst_metal > SURFACE_BAR ? 1 : 0);
    empty_writers += (all.texels < truth::TEXELS ? 1 : 0);
    if ((all.wrong != 0 || all.cut_wrong != 0 || left_out > LEFT_OUT || all.texels < truth::TEXELS) && printed[form]++ < 2) {
      std::printf("  0x%08X form %06X: %zu texels, %.2f %% left out;%s\n", hash, form, all.texels, left_out * 100, line.c_str());
    }
  }
  for (const auto& [kind, differences] : kinds) {
    std::printf("  kind %2u: %zu texels, %zu wrong, %zu cut otherwise, %zu left out; at most off: colour %.4f, specular colour %.4f, reflectance %.4f, F0 %.4f, gloss %.4f, normal %.2f deg\n",
                kind, differences.texels, differences.wrong, differences.cut_wrong, differences.left_out, differences.worst[0], differences.worst[1], differences.worst[2],
                differences.worst[3], differences.worst[4], differences.worst[5]);
  }
  size_t unnamed = 0;
  for (const auto& [hash, family] : material::WRITERS) {
    const auto found = std::ranges::lower_bound(material::WRITER_FORMS, hash, {}, &material::WriterForm::hash);
    const bool formed = found != material::WRITER_FORMS.end() && found->hash == hash;
    const bool none = material::LayoutOf(family) == material::Layout::NONE || std::ranges::find(NO_MATERIAL, hash) != NO_MATERIAL.end();
    unnamed += (formed == none ? 1 : 0);
  }
  Check(wrong_writers == 0 && failed_bind == 0 && loose_writers == 0 && empty_writers == 0,
        std::format("D1 {} writers' materials; {} with a texel over the bar, {} not drawn, {} with more than 0.5 % left out (at most {:.3f} %), {} with too few texels", compared,
                    wrong_writers, failed_bind, loose_writers, most_left_out * 100, empty_writers));
  Check(cut_writers == 0 && uncut_writers == 0, std::format("D2 the alpha cuts where the game's shader does: otherwise in {} writers; {} that can cut never did", cut_writers, uncut_writers));
  const auto form_of = [](uint32_t hash) { return std::ranges::find(material::WRITER_FORMS, hash, &material::WriterForm::hash)->form; };
  Check(std::ranges::all_of(CUT_BEFORE, [&](const auto& pair) { return form_of(pair.first) == form_of(pair.second) && (form_of(pair.first) & MATERIAL_CUTS) != 0; }),
        "D2 the writers after a depth pre-pass have the form of the sibling that cuts");
  float floor_off = 0;
  for (const Result& result : bench.Decode({.form = MATERIAL_KIND_FLOOR, .own_rows = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}})) floor_off = std::max(floor_off, LegacyOff(result));
  Check(metal_writers == 0 && floor_off <= SURFACE_BAR, std::format("D4 skin's shine its reflectance, grass without a shine, the floor Remix's legacy surface: not in {} writers, the floor {:.1e} off", metal_writers, floor_off));
  Check(matte_wrong == 0 && (matte.texels > 0 || only != 0),
        std::format("D4b the matte light of {} texels of {} writers against the game's colour x (1 - reflectance): {:.4f} off at most, over the bar in {} writers", matte.texels, matte_writers, matte.worst, matte_wrong));
  Check(matte_caught == matte_tried && (matte_tried != 0 || only != 0), std::format("D4b control, the weight 1 - the largest F0: fails on {} of {} writers whose texels show it", matte_caught, matte_tried));
  constexpr float GLOW_BAR = COLOUR_BAR * 0.0855f;  // of FIRE_BRIGHTEST
  Check((fires > 0 || only != 0) && hidden.glow <= GLOW_BAR && hidden.place <= 1e-5f && hidden.words <= 1e-6f,
        std::format("D6 {} glowing texels of {} writers: FireWeight {:.1e} off the colour's glow (bar {:.1e}), the fire map's UV {:.1e}, the words {:.1e}", hidden.glowing, fires, hidden.glow, GLOW_BAR,
                    hidden.place, hidden.words));
  Check(least_control > GLOW_BAR || only != 0, std::format("D6 control, half the burn: {:.1e} off at least", least_control));
  Check((left_layers > 0 || only != 0) && layer_off <= LAYER_BAR && (kept_grass > 0 || only != 0),
        std::format("D7 {} layers whose map is not on the card: {:.1e} off the form without the layer; grass without a dissolve map keeps {} texels", left_layers, layer_off, kept_grass));
  Check((least_tilt > NORMAL_BAR && control_grass == 0) || only != 0, std::format("D7 controls, 0 for the dirt map: {:.0f} degrees off at least; 0 for the dissolve map: {} texels of grass left", least_tilt, control_grass));
  Check((laid_texels > 0 || only != 0) && laid_off <= COLOUR_BAR, std::format("D9 {} texels of grass laid over the ground as the game's blend does: {:.4f} off at most", laid_texels, laid_off));
  Check(std::ranges::all_of(laid_controls, [](float off) { return off > COLOUR_BAR; }) || only != 0,
        std::format("D9 controls, plain colours {:.3f}, the distance's word 0 {:.3f}, g_alpha 0 {:.3f} off", laid_controls[0], laid_controls[1], laid_controls[2]));
  Check(shroud_unlike == 0, std::format("D10 the writers that read the fog of war are those with MATERIAL_SHROUD: {} are not", shroud_unlike));
  Check((shrouded > 0 && std::ranges::all_of(shroud_texels, [](size_t texels) { return texels > 0; })) || only != 0,
        std::format("D10 {} writers in the fog of war: {} texels in the world, {} {} {} {} at its edges x0 z0 x1 z1, {} outside", shrouded, shroud_texels[0], shroud_texels[1], shroud_texels[2],
                    shroud_texels[3], shroud_texels[4], shroud_texels[5]));
  Check(shroud_wrong == 0, std::format("D10 their colour as the game's own shader has it: not in {} writers", shroud_wrong));
  for (size_t control = 0; control < SHROUD_CONTROLS.size(); ++control) {
    Check(shroud_caught[control] == shroud_tried[control] && (shroud_tried[control] != 0 || only != 0),
          std::format("D10 control, {}: fails on {} of {} writers", SHROUD_CONTROLS[control], shroud_caught[control], shroud_tried[control]));
  }
  if (pair[0]) {
    Check(pair_cases > 0 && pair_apart == 0, std::format("B1 {} cases by the old tree and the new one: {} apart", pair_cases, pair_apart));
    Check((fire_reads > 0 && fire_reads_wrong == 0) || only != 0, std::format("B3 0x066ED02C reads 5 maps where it does not burn (7 before), 7 at burn .3: otherwise {} times", fire_reads_wrong));
  }
  Check(level_reads > 0 && level_off <= LEVEL_BAR, std::format("D8 {:.0f} reads at the level of their own place: {:.4f} off at most", level_reads, level_off));
  Check(unscaled_reads == 0, std::format("D8 control, the first UV's level for all maps: off in {} of {} writers with a scaled map", scaled_writers - unscaled_reads, scaled_writers));
  const auto tried_of = [&](Fault fault) { return tried[static_cast<size_t>(fault)]; };
  Check(second_wrong == 0 && (only != 0 || (second_writers == SECOND_WRITERS && tried_of(Fault::NO_SECOND_COLOUR) == SECOND_WRITERS && tried_of(Fault::SECOND_AT_FIRST_UV) == SECOND_WRITERS
                                             && tried_of(Fault::SECOND_SRGB) == SECOND_WRITERS && tried_of(Fault::SECOND_BEHIND_SNOW) == SECOND_WRITERS
                                             && tried_of(Fault::SECOND_BEHIND_FIRE) == SECOND_FIRE_WRITERS)),
        std::format("D5 {} writers read a second colour map, {} have another form; its faults asked of {}, {} of them with a fire", second_writers, second_wrong,
                    tried_of(Fault::NO_SECOND_COLOUR), tried_of(Fault::SECOND_BEHIND_FIRE)));
  Check(unnamed == 0, std::format("D writers: {} compared, {} of the game's debug views take the floor, {} neither", compared, floor, unnamed));
  for (size_t f = 1; f < missed.size(); ++f) {
    std::string which;
    for (size_t i = 0; i < std::min<size_t>(missed[f].size(), 12); ++i) which += std::format(" {:08X}", missed[f][i]);
    Check(missed[f].empty() && (tried[f] != 0 || only != 0), std::format("D5 control, {}: fails on {} of {} writers{}", FAULT_NAMES[f], tried[f] - missed[f].size(), tried[f], which));
  }
  CheckAddresses(device.Get(), context.Get(), Load(argv[4]));
  std::printf("%s: %d failed; %.1f s, peak %.2f GB\n", failures == 0 ? "ALL PASS" : "FAILED", failures, double(GetTickCount64() - start) / 1000.0, tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
