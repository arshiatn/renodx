// Fog Strength on the layers that carry the game's fog themselves (src/games/twattila/fog_layers.hpp).
// NVIDIA room: none (looked at NV-SDK rooms' table: no room has a game's shader that carries its own fog); the measure is the game's own bytes, for
// our patch and Attila's data.
// fog_layers.exe bytes <the game's .cso folder>;<another> <The Dawnless Days' .cso folder> (no card)
//   B1. Patch takes 1,042 of the game's shaders and 311 of the mod's, no other; the add-on's list is the census' 606 (rows.h).
//   B2. Each of them, by Microsoft's own disassembler: the game's lines, one more temp, one constant buffer declared, and the seven
//       instructions; for the 606 they stand right behind the fog's whole share as the census read it (rows.h: slot, register, component).
//   B3. No bytes, a cut program, a program with a constant buffer at b7: refused.
// fog_layers.exe drawn <the game's .cso folders> <the mod's> [hash,hash...] (4K, on the card): 566 of the 606, each through the add-on's own create
//   callback, on tw_vanilla_exact's inputs. The other 40 (leaves, grass) write lists and no target: their bytes alone are checked.
//   The reference is the game's own bytes, three pictures: G the draw, S without its fog buffer (share 0), A with a black fog = S x (1 - o).
//   L1. The strength's buffer unbound: every target's bits are G's.
//   L2. Strength 0: every target's bits are S's.
//   L3. Strength 2: with the black fog |A2 x S - A1 x A1| within 2e-5 of the square of the brightest; with its colour
//       (G2 - A2) x (S - A1) = (G1 - A1) x (S - A2), the same bar. Not for the 12 rows with a clamp, a power or a lookup behind their fog.
//   L3b. An even fog h at every pixel (no distance fog, no clear distance): ours at .3 and strength 2 is the game's at .51, at strength .5 its at
//       1 - sqrt(.7): within 2e-5 of the brighter one, 3.1e-5 behind a lookup (two steps of the sampler's 1/256).
//   Kept. A channel that the game's fog does not change keeps G's bits at 0 and 2.
//   VOID (fails): under 30 % of the pixels with a share of .1 to .9 (the 12: with any fog; L3b: drawn).
#include "test/tw_particle_history/mock_reshade.hpp"  // ahead of the others: its reshade::api names

#define main VanillaMain
#include "test/tw_vanilla_exact/tests.cpp"
#undef main

#include <set>
#include <span>

#include "src/games/twattila/fog_layers.hpp"
#include "test/tw_fog_layers/rows.h"

namespace dxbc = twattila::dxbc;
namespace fog = twattila::fog_layers;

extern "C" __declspec(dllexport) const char* const NAME = "Fog layers test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

static int failures = 0;
static void Bar(bool passed, const std::string& what) {
  if (!passed && ++failures <= 60) std::printf("FAIL %s\n", what.c_str());
}

using Files = std::map<uint32_t, std::filesystem::path>;

// The pixel shaders of `folders` (between them a ;), by their names' hash.
static Files PixelShaders(const std::string& folders) {
  Files files;
  std::stringstream list(folders);
  for (std::string folder; std::getline(list, folder, ';');) {
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      const std::string name = entry.path().filename().string();
      if (name.starts_with("0x") && name.ends_with(".cso") && name.find(".ps_") != std::string::npos) {
        files.try_emplace(std::stoul(name.substr(2, 8), nullptr, 16), entry.path());
      }
    }
  }
  return files;
}

// The listing's lines of code, without their indents.
static std::vector<std::string> Listing(std::span<const uint8_t> code) {
  ComPtr<ID3DBlob> text;
  if (FAILED(D3DDisassemble(code.data(), code.size(), 0, nullptr, &text))) return {};
  std::stringstream all{std::string(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize())};
  std::vector<std::string> lines;
  for (std::string line; std::getline(all, line);) {
    line.erase(0, line.find_first_not_of(' '));
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\0')) line.pop_back();
    if (!line.empty() && !line.starts_with("//")) lines.push_back(line);
  }
  return lines;
}

// B2: `after` is `before` and our lines. Its answer: the line in front of ours; empty: it is not.
static std::string LineInFront(const std::vector<std::string>& before, const std::vector<std::string>& after) {
  constexpr std::string_view TEMPS = "dcl_temps ";
  constexpr std::string_view SHARE = "mul_sat r";
  size_t old = 0;
  size_t at = 0;
  uint32_t temps = 0;
  std::string front;
  for (; at < after.size(); ++at) {
    const std::string& line = after[at];
    if (temps == 0 && line == "dcl_constantbuffer CB7[1], immediateIndexed" && old < before.size() && before[old].starts_with(TEMPS)) {
      temps = std::stoul(before[old].substr(TEMPS.size()));
      if (++at >= after.size() || after[at] != std::string(TEMPS) + std::to_string(temps + 1)) return {};
      ++old;
      continue;
    }
    if (old < before.size() && line == before[old]) {
      ++old;
      continue;
    }
    if (!front.empty() || old == 0 || temps == 0 || !before[old - 1].starts_with(SHARE)) return {};
    front = before[old - 1];
    const std::string share = front.substr(SHARE.size() - 1, front.find(',') - SHARE.size() + 1);
    const std::string own = "r" + std::to_string(temps) + ".x";
    const std::array<std::string, 7> ours = {
        "add " + own + ", -" + share + ", l(1.000000)",
        "max " + own + ", " + own + ", l(0.001000)",
        "log " + own + ", " + own,
        "mul " + own + ", " + own + ", cb7[0].x",
        "exp " + own + ", " + own,
        "add " + own + ", -" + own + ", l(1.000000)",
        "movc " + share + ", cb7[0].y, " + own + ", " + share,
    };
    for (size_t i = 0; i < ours.size(); ++i) {
      if (at + i >= after.size() || after[at + i] != ours[i]) return {};
    }
    at += ours.size() - 1;
  }
  return (old == before.size()) ? front : std::string();
}

static void BytesTests(const Files& game, const Files& mod) {
  std::set<uint32_t> census;
  for (const FogLine& row : FOG_LINES) census.insert(row.hash);
  Bar(std::ranges::equal(census, fog::LAYERS), "B1 the add-on's list is not the census' (" + std::to_string(fog::LAYERS.size()) + " of " + std::to_string(census.size()) + ")");
  std::array<uint32_t, 2> taken = {};
  for (const auto& [files, of_the_mod] : {std::pair(&game, false), std::pair(&mod, true)}) {
    for (const auto& [hash, path] : *files) {
      if (of_the_mod && game.contains(hash)) continue;
      const std::vector<uint8_t> code = ReadFile(path);
      const std::vector<uint8_t> patched = fog::Patch(code);
      const auto row = std::ranges::find(FOG_LINES, hash, &FogLine::hash);
      if (patched.empty()) {
        Bar(row == FOG_LINES.end(), std::format("B1 {:08X} is refused", hash));
        continue;
      }
      ++taken[of_the_mod ? 1 : 0];
      const std::string front = LineInFront(Listing(code), Listing(patched));
      Bar(!front.empty(), std::format("B2 {:08X} is not the game's lines and ours", hash));
      if (row == FOG_LINES.end()) continue;
      Bar(front.starts_with(std::format("mul_sat r{}.{},", row->temp, row->component)),
          std::format("B2 {:08X} stands behind \"{}\", the census read r{}.{}", hash, front, row->temp, row->component));
      const auto reflection = dxbc::ReadReflection(code);
      const auto* buffer = (reflection ? reflection->FindBinding("fog_VS_PS", dxbc::Reflection::KIND_CONSTANT_BUFFER) : nullptr);
      Bar(buffer != nullptr && buffer->slot == row->slot, std::format("B2 {:08X} has its fog at another slot than b{}", hash, row->slot));
    }
  }
  Bar(taken == std::array{1042u, 311u}, std::format("B1 takes {} of the game's and {} of the mod's, not 1042 and 311", taken[0], taken[1]));
  std::printf("bytes: %u of the game's and %u of the mod's shaders, %zu in the add-on's list\n", taken[0], taken[1], fog::LAYERS.size());

  const std::vector<uint8_t> river = ReadFile(game.at(0x2E9F5935));
  const std::vector<uint8_t> patched = fog::Patch(river);
  Bar(fog::Patch({}).empty(), "B3 no bytes give a shader");
  Bar(fog::Patch(std::span(river).first(river.size() / 2)).empty(), "B3 half a file gives a shader");
  Bar(!patched.empty() && fog::Patch(patched).empty(), "B3 a program with a constant buffer at b7 is patched");
}

// What the fog's buffer says (fog_VS_PS c0 to c2).
using FogValues = std::array<float, 12>;

struct Scene {
  Setup setup;  // without the fog's buffer
  ComPtr<ID3D11VertexShader> vertex;
  UINT fog_slot = 0;
};

// A picture of the frame's size, its colours between .05 and .95 and its alpha one value: what a cut-out keeps.
static ID3D11ShaderResourceView* Material(float alpha) {
  static std::map<float, ComPtr<ID3D11ShaderResourceView>> made;
  auto& view = made[alpha];
  if (!view) {
    std::vector<Float4> texels(size_t{WIDTH} * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        Float4& texel = texels[size_t{y} * WIDTH + x];
        texel = Texel(Kind::MASK, x, y, 0, WIDTH, HEIGHT);
        texel[3] = alpha;
      }
    }
    view = BindTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data(), sizeof(Float4));
  }
  return view.Get();
}

// The campaign's planes of unseen land.
constexpr std::array<uint32_t, 3> SHROUD_PLANES = {0x40BF520A, 0xCCDAC449, 0xF5F72EFF};

static Scene MakeScene(const Shader& game, uint32_t game_hash, const std::array<float, 3>& camera) {
  Scene scene = {.setup = MakeSetup(game, game, {}, "", "", false, false)};
  scene.setup.constants.clear();
  bool layered = false;  // eight pictures over each other, cut off outside their own 0 to 1
  for (const auto& bind : Bindings(game.reflection.Get())) {
    const std::string_view name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      if (name == "fog_VS_PS") {
        scene.fog_slot = bind.BindPoint;
        continue;
      }
      std::vector<uint32_t> words = GameConstants(game.reflection.Get(), bind.Name, bind.BindPoint, scene.setup.frame, "");
      const auto set = [&words](size_t first, std::initializer_list<float> values) {
        for (const float value : values) {
          if (first < words.size()) words[first++] = std::bit_cast<uint32_t>(value);
        }
      };
      if (name == "camera_VS_PS") {
        set(0, {camera[0], camera[1], camera[2]});
        set(34 * 4, {-1e9f, -1e9f, 1e9f, 1e9f});  // g_clip_rect
      } else if (name == "lighting_VS_PS" && std::ranges::find(SHROUD_PLANES, game_hash) != SHROUD_PLANES.end()) {
        set(1, {0.3f, -0.8f, 0.5f});  // their colour is the sun's from above alone
      } else if (name == "texture_blend_PS") {
        layered = true;
      } else if (name == "shroud_PS") {
        set(4, {-2.f, -2.f, 2.f, 2.f});  // the campaign's world around the plane
      } else if (name == "cb_vfx_emitter_constants_common") {
        std::ranges::fill(words, 0x01000000u);  // the emitters' fog flag
      }
      scene.setup.constants.emplace_back(bind.BindPoint, ConstantBuffer(words));
    } else if (bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D && bind.ReturnType == D3D_RETURN_TYPE_FLOAT) {
      const Kind kind = KindOf(name, false);
      if (kind != Kind::MASK && kind != Kind::SCENE) continue;
      for (auto& [slot, view] : scene.setup.views) {
        if (slot == bind.BindPoint) view = Material(name == "s_shroud" ? 0.3f : 0.98f);  // eight of them multiplied are still over a half (rigidtextureblend)
      }
    }
  }
  // The place in the world stays the generator's (about a unit cube). Given: the untextured colour (alive), the dissolve (none), the 3D cut (none).
  scene.vertex = VertexShaderFor(game.reflection.Get(), false,
                                 std::string("COLOR2=0.3,0.3,0.3,0.9;TEXCOORD8=1,0.5,0.2,1;TEXCOORD9=0.3,0.3,0,0")
                                     + (layered ? ";COLOR0=0.4,0.4,0.6,0.6;COLOR1=0.4,0.4,0.6,0.6;COLOR3=0.4,0.4,0.6,0.6;TEXCOORD5=0.3,0,0.3,0.3" : ""));
  return scene;
}

// `strength`: what stands at b7 (none: nothing); `values`: the fog's buffer (none: unbound).
static Output Draw(const Scene& scene, const Shader& game, ID3D11PixelShader* pixel, const std::optional<FogValues>& values, std::optional<float> strength) {
  Setup setup = scene.setup;
  const auto bind = [&setup](UINT slot, std::span<const float> floats) {
    std::vector<uint32_t> words;
    for (const float value : floats) words.push_back(std::bit_cast<uint32_t>(value));
    setup.constants.emplace_back(slot, ConstantBuffer(words));
  };
  if (values) bind(scene.fog_slot, *values);
  if (strength) bind(fog::SLOT, std::array{*strength, 1.f, 0.f, 0.f});
  return DrawPixel(pixel, game.reflection.Get(), scene.vertex.Get(), setup);
}

// What the judge counts of a target's channel.
enum Count : UINT { DRAWN, FOGGED, MIDDLE, UNLIKE_GAME, UNLIKE_UNFOGGED, NOT_KEPT, WRONG_BLACK, WRONG_COLOUR, STILL, WORST_BLACK, WORST_COLOUR, COUNTS };
using Counts = std::array<std::array<uint32_t, COUNTS>, 4>;

constexpr char JUDGE[] = R"(
Texture2DArray<uint4> pictures[7] : register(t0);
RWByteAddressBuffer counts : register(u0);
cbuffer Judge : register(b0) { uint2 size; float bar; uint unused; };
static const uint SENTINEL = 0xC0DEDBADu;
groupshared uint tally[4 * COUNTS];
bool Same(uint a, uint b) { return a == b || ((a | b) << 1) == 0; }  // +0 and -0 are one value
bool Finite(uint bits) { return (bits & 0x7F800000u) != 0x7F800000u; }
void Add(uint channel, uint what) { InterlockedAdd(tally[channel * COUNTS + what], 1); }
void Worst(uint channel, uint what, float value) { InterlockedMax(tally[channel * COUNTS + what], asuint(value)); }
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  if (index < 4 * COUNTS) tally[index] = 0;
  GroupMemoryBarrierWithGroupSync();
  if (all(id.xy < size)) {
    uint4 texel[7];
    [unroll] for (uint p = 0; p < 7; ++p) texel[p] = pictures[p].Load(int4(id.xy, 0, 0));
    [unroll] for (uint c = 0; c < 4; ++c) {
      const uint game = texel[0][c];
      if (game == SENTINEL) {
#ifdef EVEN
        if (texel[1][c] != SENTINEL || texel[3][c] != SENTINEL) Add(c, WRONG_COLOUR);
#else
        if (texel[3][c] != SENTINEL) Add(c, UNLIKE_GAME);
        if (texel[4][c] != SENTINEL) Add(c, UNLIKE_UNFOGGED);
#endif
        continue;
      }
      Add(c, DRAWN);
#ifdef EVEN
      // The game's at .51 and ours at .3 and 2; the game's at 1 - sqrt(.7) and ours at .3 and .5.
      [unroll] for (uint pair = 0; pair < 2; ++pair) {
        if (!Finite(texel[2 * pair][c])) continue;
        precise const float wanted = asfloat(texel[2 * pair][c]);
        precise const float got = asfloat(texel[2 * pair + 1][c]);
        precise const float apart = abs(got - wanted) / max(max(abs(got), abs(wanted)), 1e-20f);
        if (!(apart <= bar)) Add(c, WRONG_COLOUR);
        Worst(c, WORST_COLOUR, apart);
      }
#else
      if (!Same(game, texel[3][c])) Add(c, UNLIKE_GAME);
      if (!Same(texel[1][c], texel[4][c])) Add(c, UNLIKE_UNFOGGED);
      if (!Same(game, texel[4][c]) || !Same(game, texel[6][c])) Add(c, NOT_KEPT);
      if (!Same(game, texel[1][c])) Add(c, FOGGED);
      if (Same(game, texel[6][c])) Add(c, STILL);
      if (!Finite(game) || !Finite(texel[1][c]) || !Finite(texel[2][c])) continue;
      precise const float coloured = asfloat(game);
      precise const float plain = asfloat(texel[1][c]);
      precise const float black = asfloat(texel[2][c]);
      precise const float ours_black = asfloat(texel[5][c]);
      precise const float ours_coloured = asfloat(texel[6][c]);
      const float share = 1.f - black / plain;
      if (abs(plain) > 1e-6f && share > .1f && share < .9f) Add(c, MIDDLE);
      const float brightest = max(max(abs(plain), abs(coloured)), max(abs(ours_coloured), 1e-15f));
      precise const float first = abs(ours_black * plain - black * black) / (brightest * brightest);
      precise const float second = abs((ours_coloured - ours_black) * (plain - black) - (coloured - black) * (plain - ours_black)) / (brightest * brightest);
      if (!(first <= bar)) Add(c, WRONG_BLACK);
      if (!(second <= bar)) Add(c, WRONG_COLOUR);
      Worst(c, WORST_BLACK, first);
      Worst(c, WORST_COLOUR, second);
#endif
    }
  }
  GroupMemoryBarrierWithGroupSync();
  if (index < 4 * COUNTS) {
    uint before;
    if (index % COUNTS >= WORST_BLACK) counts.InterlockedMax(index * 4, tally[index], before);
    else counts.InterlockedAdd(index * 4, tally[index], before);
  }
}
)";

static Counts Judge(const std::array<const Output*, 7>& pictures, size_t target, bool even, float bar) {
  static std::array<ComPtr<ID3D11ComputeShader>, 2> shaders;
  auto& shader = shaders[even ? 1 : 0];
  if (!shader) {
    constexpr std::array NAMES = {"DRAWN", "FOGGED", "MIDDLE", "UNLIKE_GAME", "UNLIKE_UNFOGGED", "NOT_KEPT", "WRONG_BLACK", "WRONG_COLOUR", "STILL", "WORST_BLACK", "WORST_COLOUR", "COUNTS"};
    std::vector<std::string> numbers;
    for (size_t i = 0; i < NAMES.size(); ++i) numbers.push_back(std::to_string(i));
    std::vector<D3D_SHADER_MACRO> macros;
    for (size_t i = 0; i < NAMES.size(); ++i) macros.push_back({NAMES[i], numbers[i].c_str()});
    if (even) macros.push_back({"EVEN", "1"});
    macros.push_back({});
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(JUDGE, sizeof(JUDGE) - 1, nullptr, macros.data(), nullptr, "main", "cs_5_0", D3DCOMPILE_IEEE_STRICTNESS, 0, &code, &errors))) {
      std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    }
    REQUIRE(code);
    REQUIRE(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)));
  }
  constexpr UINT BYTES = 4 * COUNTS * 4;
  const D3D11_BUFFER_DESC desc = {.ByteWidth = BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  constexpr std::array<uint32_t, 4 * COUNTS> ZEROS = {};
  const D3D11_SUBRESOURCE_DATA zeros = {.pSysMem = ZEROS.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &zeros, &buffer)));
  D3D11_UNORDERED_ACCESS_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  view_desc.Buffer = {0, 4 * COUNTS, D3D11_BUFFER_UAV_FLAG_RAW};
  ComPtr<ID3D11UnorderedAccessView> view;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), &view_desc, &view)));
  D3D11_SHADER_RESOURCE_VIEW_DESC picture_desc = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY};
  picture_desc.Texture2DArray = {0, 1, 0, 1};
  for (UINT i = 0; i < pictures.size(); ++i) {
    if (pictures[i] == nullptr) continue;
    ComPtr<ID3D11ShaderResourceView> picture;
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(pictures[i]->targets[target].Get(), &picture_desc, &picture)));
    context->CSSetShaderResources(i, 1, picture.GetAddressOf());
  }
  const ComPtr<ID3D11Buffer> constants = ConstantBuffer({WIDTH, HEIGHT, std::bit_cast<uint32_t>(bar), 0});
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, view.GetAddressOf(), nullptr);
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->Dispatch((WIDTH + 15) / 16, (HEIGHT + 15) / 16, 1);
  context->ClearState();
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  Counts counts = {};
  std::memcpy(counts.data(), mapped.pData, sizeof(counts));
  context->Unmap(staging.Get(), 0);
  return counts;
}

// A colour behind the fog: a clamp and a power, or a brightness curve and a lookup picture (N of 1/256).
constexpr std::array<uint32_t, 6> CLAMPED = {0x02EAFEAD, 0xD5428B97, 0x03B081BA, 0x18E61789, 0x9BA9C52B, 0x9BC45B7A};
constexpr std::array<uint32_t, 6> LOOKED_UP = {0x0124E91B, 0x274B8CD1, 0xAFA39BBE, 0x0AF71080, 0xAA201AB1, 0xE9A5753D};
constexpr float SHARE_BAR = 2e-5f;
constexpr float LOOKUP_BAR = 3.1e-5f;

static void DrawnTests(const Files& files, const std::string& only) {
  mock::Device creator;
  constexpr double PIXELS = double{WIDTH} * HEIGHT;
  // The generator's place in the world is about a unit cube: the fog's densest metre .4 m, its clear distance .3 m, the camera in the middle.
  constexpr FogValues COLOURED = {.5f, .6f, .8f, .5f, .9996f, .9f, 0.f, 1.f, .2f, .5f, .3f, 0.f};
  constexpr FogValues BLACK = {0.f, 0.f, 0.f, .5f, .9996f, .9f, 0.f, 1.f, .2f, 0.f, .3f, 0.f};
  const auto even = [](double share) { return FogValues{.5f, .6f, .8f, .5f, .9996f, 0.f, 0.f, 1e6f, static_cast<float>(share), 0.f, .001f, 0.f}; };
  uint32_t drawn = 0, products = 0, without_targets = 0;
  float worst = 0.f, worst_even = 0.f;
  for (const FogLine& row : FOG_LINES) {
    const std::string name = std::format("{:08X}", row.hash);
    if (!only.empty() && !Has(only, name)) continue;
    const Shader game = LoadShader(files.at(row.hash));
    REQUIRE(game.reflection);
    if (Signature(game.reflection.Get(), true).empty()) {
      ++without_targets;
      continue;
    }
    ++drawn;
    // As the game creates it, through the add-on's callback.
    reshade::api::shader_desc desc = {.code = game.code.data(), .code_size = game.code.size()};
    const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = &desc};
    fog::internal::OnCreatePipeline(&creator, {}, 1, &subobject);
    ComPtr<ID3D11PixelShader> the_games;
    ComPtr<ID3D11PixelShader> ours;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(game.code.data(), game.code.size(), nullptr, &the_games)));
    if (FAILED(device->CreatePixelShader(desc.code, desc.code_size, nullptr, &ours))) {
      Bar(false, name + ": D3D11 refuses our bytes");
      continue;
    }
    const bool looked_up = std::ranges::find(LOOKED_UP, row.hash) != LOOKED_UP.end();
    const bool curved = looked_up || std::ranges::find(CLAMPED, row.hash) != CLAMPED.end();
    products += curved ? 0 : 1;
    std::string said;
    std::vector<std::array<bool, 4>> fogged;
    {
      const Scene scene = MakeScene(game, row.hash, {.5f, .5f, .75f});
      const std::array<Output, 7> pictures = {
          Draw(scene, game, the_games.Get(), COLOURED, {}), Draw(scene, game, the_games.Get(), {}, {}), Draw(scene, game, the_games.Get(), BLACK, {}),
          Draw(scene, game, ours.Get(), COLOURED, {}), Draw(scene, game, ours.Get(), COLOURED, 0.f), Draw(scene, game, ours.Get(), BLACK, 2.f),
          Draw(scene, game, ours.Get(), COLOURED, 2.f)};
      std::array<const Output*, 7> list = {};
      std::ranges::transform(pictures, list.begin(), [](const Output& picture) { return &picture; });
      double most = 0.;
      for (size_t target = 0; target < pictures[0].targets.size(); ++target) {
        const Counts counts = Judge(list, target, false, SHARE_BAR);
        auto& changed = fogged.emplace_back();
        for (size_t c = 0; c < 4; ++c) {
          const auto& count = counts[c];
          const auto add = [&](const char* what, uint32_t value) {
            if (value != 0) said += std::format(" o{}.{} {} {};", target, "xyzw"[c], what, value);
          };
          changed[c] = count[FOGGED] != 0;
          add("L1 unlike the game's:", count[UNLIKE_GAME]);
          add("L2 unlike no fog:", count[UNLIKE_UNFOGGED]);
          if (!changed[c]) {
            add("not kept:", count[NOT_KEPT]);
            continue;
          }
          most = std::max(most, (curved ? count[FOGGED] : count[MIDDLE]) / PIXELS);
          // The control: at strength 2 it is another picture (one that is still the game's proves nothing).
          if (count[STILL] > count[DRAWN] / 2) add("at 2 still the game's:", count[STILL]);
          if (curved) continue;
          add("L3 black:", count[WRONG_BLACK]);
          add("L3 colour:", count[WRONG_COLOUR]);
          worst = std::max({worst, std::bit_cast<float>(count[WORST_BLACK]), std::bit_cast<float>(count[WORST_COLOUR])});
        }
      }
      if (most < .3) said += std::format(" VOID: fog on {:.1f} % of the pixels;", 100. * most);
    }
    {
      // Away from the camera: every pixel is past the clear distance.
      const Scene scene = MakeScene(game, row.hash, {-1.f, .5f, -1.f});
      const std::array<Output, 4> pictures = {
          Draw(scene, game, the_games.Get(), even(.51), {}), Draw(scene, game, ours.Get(), even(.3), 2.f), Draw(scene, game, the_games.Get(), even(1. - std::sqrt(.7)), {}),
          Draw(scene, game, ours.Get(), even(.3), .5f)};
      const std::array<const Output*, 7> list = {&pictures[0], &pictures[1], &pictures[2], &pictures[3]};
      double most = 0.;
      for (size_t target = 0; target < pictures[0].targets.size(); ++target) {
        const Counts counts = Judge(list, target, true, looked_up ? LOOKUP_BAR : SHARE_BAR);
        for (size_t c = 0; c < 4; ++c) {
          if (counts[c][WRONG_COLOUR] != 0) said += std::format(" o{}.{} L3b {};", target, "xyzw"[c], counts[c][WRONG_COLOUR]);
          if (fogged[target][c]) most = std::max(most, counts[c][DRAWN] / PIXELS);
          worst_even = std::max(worst_even, std::bit_cast<float>(counts[c][WORST_COLOUR]));
        }
      }
      if (most < .3) said += std::format(" VOID: L3b drawn on {:.1f} %;", 100. * most);
    }
    Bar(said.empty(), name + ":" + said);
  }
  std::printf("drawn: %u rows, %u of them with L3; %u write no target (bytes only). Worst L3 %.2g, L3b %.2g\n", drawn, products, without_targets, worst, worst_even);
  if (only.empty()) Bar(drawn == 566 && products == 554 && without_targets == 40, "the rows are not 566, 554 and 40");
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const std::string part = argv[1];
  Files game = PixelShaders(argv[2]);
  const Files mod = PixelShaders(argv[3]);
  if (part == "bytes") {
    BytesTests(game, mod);
  } else {
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
    game.insert(mod.begin(), mod.end());
    DrawnTests(game, argc > 4 ? argv[4] : "");
  }
  std::printf("FOG LAYERS, %s: %s (%d)\n", part.c_str(), failures == 0 ? "ALL PASSED" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
