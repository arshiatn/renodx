// Part 16 (tests.cpp includes this behind its own helpers): below 100% render scale the view is its targets' top-left part.
// src/games/twwarhammer3 water_bend.hpp and depth_address.hpp against the game's own shaders at 100%: every shader of both tables, its game
// bytes and the copy the add-on makes, over a sheet of water that fills the view (a bed 2.7 m under it to 0.3 m over it, waves out of its textures, its
// constants by their names, whole numbers 0) into a corner of a 3840 x 2160 target, with every picture of the screen in the same corner.
// Written before any run of this program (R-3408; N: wbn2 section 4, w3da section 3, w3lc section 3):
// A. THE COUNT, first: 28 waters (20 bent reads, six battle waters, two that read the bed without a bend alone), 34 reads without a bend held
//    and 5 depth reads patched, 33 of 33 by the test's own list. PLANTED: a table without its first row; a row with another shader's operands
//    is refused.
// B. THE SAME BED: the copy at 50% x 33% (the six battle waters, whose step around their read is one number for both ways, at 50%) against the
//    game's shader in a target as large as the view: at most 0.1 % of the pixels further apart than 1 % + .002, in the 92 % of the view that no
//    bend leaves. CONTROL: the game's own shader there: at least 1 % (the first of 8 sets of constants that shows it; none: a fault of this
//    test). PLANTED, each at least 1 %: the factor g_screen_size.zw left out, x and y swapped (not the battle waters').
//    The two plain rivers hold both cures; PLANTED: without their depth read's.
// C. THE DRAWN EDGE: the 28 at 1920 x 1080 and at 2227 x 1252 with the undrawn part of the depth and of the bed filled in two ways, the bed's
//    sampler clamping and wrapping (which one the game binds stands in no recording): the same bits in every pixel. PLANTED, each on every
//    water that has the read, with the first of the 8 sets of constants that shows it: the bent read without its stop; with one pixel in place
//    of two (at 2227 alone, at 1920 on none); without its stop at the left and top (wrapping); the read without a bend not held; held one pixel
//    inside in place of the last drawn texel's middle (at 2227 alone, at 1920 on none).
// D. THE DEPTH READS: marker, decal and force field at 50% x 33% and at 50%: the bits of the game's shader in a target as large as the view. CONTROL: the
//    game's own there differ. PLANTED: z and w swapped, the two constants swapped. All five at 100 % (3840 x 2160, 3440 x
//    1440, 2560 x 1440), three draws each: no pixel that is apart from two
//    pictures of the game's in all three.
// E. THE DRAW: at 100 % the game's own shader is bound (campaign sea, battle water, a river), below it ours, and the game's again after it; a
//    device's end takes its copies. PLANTED: the viewport one pixel smaller is no 100 %.
namespace below_100 {

namespace bend = twwarhammer3::water_bend;
namespace depth = twwarhammer3::depth_address;
namespace dxbc = twattila::dxbc;

struct Size {
  UINT width = 0;
  UINT height = 0;
};
constexpr Size TARGET = {PASS_WIDTH, PASS_HEIGHT};
constexpr std::array<uint32_t, 20> WATERS = {0x034010C4, 0x6D223EA5, 0x0468A49E, 0x1618909A, 0x2DD3026D, 0xE7FC60E9, 0xE668E3BD, 0xEB1CCC82, 0x83A40ABC, 0x9568DAF1,
                                             0x9A3034F3, 0x9E65F0F9, 0xDB6A9874, 0x43B1D3D4, 0x4DD54114, 0x68AF37B1, 0x71F70E3F, 0xE3CA2AAE, 0x598DB0CE, 0x88AC7B3D};
constexpr std::array<uint32_t, 6> BATTLE_WATERS = {0x2076D289, 0x281B184D, 0x7F46A5A9, 0x429AFE64, 0xDFA2AEA2, 0x9A4DFB07};
constexpr std::array<uint32_t, 2> STILL_WATERS = {0x182ADF39, 0x928CB5E0};
constexpr std::array<uint32_t, 5> DEPTH_READS = {0x9568DAF1, 0x9A3034F3, 0x71260869, 0x7973A4E1, 0xDE836EF9};

using Code = std::vector<uint8_t>;
using Targets = std::vector<std::vector<float>>;  // each target's view, four floats a pixel

static Code Bent(const Code& code, uint32_t hash) {
  const auto read = std::ranges::find(bend::READS, hash, &bend::BedRead::hash);
  return read == bend::READS.end() ? Code{} : bend::Patch(code, *read);
}

static Code DepthMoved(const Code& code, uint32_t hash) {
  const auto read = std::ranges::find(depth::READS, hash, &depth::Read::hash);
  return read == depth::READS.end() ? Code{} : depth::Patch(code, read->at);
}

// `code` with the one instruction that `matches` (its tokens) handed to `edit` (all tokens, where it begins); empty: not one.
template <typename Matches, typename Edit>
static Code Planted(const Code& code, const Matches& matches, const Edit& edit) {
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  std::vector<size_t> found;
  for (size_t at = 2; at < tokens.size(); at += dxbc::Length(tokens, at)) {
    if (matches(std::span(tokens).subspan(at, dxbc::Length(tokens, at)))) found.push_back(at);
  }
  if (found.size() != 1) return {};
  edit(&tokens, found[0]);
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

static void Erase(std::vector<uint32_t>* tokens, size_t at, size_t count) {
  tokens->erase(tokens->begin() + static_cast<ptrdiff_t>(at), tokens->begin() + static_cast<ptrdiff_t>(at + count));
}

enum class Fault : uint8_t { SIZE, SWAPPED, NO_STOP, ONE_PIXEL, NO_LEFT_STOP };
// The bend's copy (water_bend.hpp: mad 10 tokens, add 9, min 7, add 8, max 7, mul 8) with a fault in it.
static Code PlantedBend(const Code& code, Fault fault) {
  return Planted(
      code, [](std::span<const uint32_t> words) { return words.size() == 7 && words[0] == (dxbc::OP_MIN | (7u << 24)) && words[6] == 0xC0000000; },
      [&](std::vector<uint32_t>* tokens, size_t stop) {
        switch (fault) {
          case Fault::SIZE:         Erase(tokens, stop + 22, 8); break;
          case Fault::SWAPPED:      (*tokens)[stop - 14] ^= 0x550; break;
          case Fault::NO_STOP:      Erase(tokens, stop - 9, 24); break;
          case Fault::ONE_PIXEL:    (*tokens)[stop + 6] = 0xBF800000; break;
          case Fault::NO_LEFT_STOP: Erase(tokens, stop + 15, 7); break;
        }
      });
}

// Where the reads without a bend are held (water_bend.hpp: mul 8 tokens, this 5, mad 9, min 7, max 7, mul 8, the read).
static std::vector<size_t> Holds(const Code& code) {
  const dxbc::Program program = dxbc::Read(code);
  const auto& tokens = program.tokens;
  std::vector<size_t> found;
  for (size_t at = 2; at < tokens.size(); at += dxbc::Length(tokens, at)) {
    if (at >= 10 && tokens[at] == (dxbc::OP_ROUND_NI | (5u << 24)) && tokens[at + 2] == tokens[at + 4] && tokens[at - 1] == 0x3F000000 && tokens[at - 3] == 39) found.push_back(at);
  }
  return found;
}

// Its copy with those reads not held at the last drawn texel's middle: held `one_pixel` inside, or not at all.
static Code PlantedStill(const Code& code, bool one_pixel) {
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  const auto holds = Holds(code);
  for (auto at = holds.rbegin(); at != holds.rend(); ++at) {
    if (one_pixel) {
      // floor(2 x (view / 2)) x 1 - 1
      tokens[*at - 1] = 0x3F800000;
      tokens[*at + 11] = 0x3F800000;
    } else {
      // floor(8 x view) x 2 - 1: past every pixel.
      tokens[*at - 1] = 0x41000000;
    }
  }
  return holds.empty() ? Code{} : dxbc::Write(code, program);
}

static ComPtr<ID3D11ShaderResourceView> Picture(Size size, DXGI_FORMAT format, UINT slices, bool cube, const std::vector<float>& values) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = size.width, .Height = size.height, .MipLevels = 1, .ArraySize = slices, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = (cube ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u)};
  const D3D11_SUBRESOURCE_DATA whole = {.pSysMem = values.data(), .SysMemPitch = size.width * (format == DXGI_FORMAT_R32_FLOAT ? 4 : 16)};
  const std::vector<D3D11_SUBRESOURCE_DATA> data(slices, whole);
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
  view_desc.Texture2D = {.MipLevels = 1};
  if (cube) {
    view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
    view_desc.TextureCubeArray = {.MipLevels = 1, .NumCubes = slices / 6};
  } else if (slices > 1) {
    view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    view_desc.Texture2DArray = {.MipLevels = 1, .ArraySize = slices};
  }
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, data.data(), &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), &view_desc, &view)), "part 16: a picture");
  return view;
}

constexpr double CAMERA_HEIGHT = 3.0;
// The camera over the water (y = 0), every pixel of its view on the water. One view for every size of the picture.
struct Camera {
  Matrix view = View({0.0, CAMERA_HEIGHT, 0.0}, 0.0, 0.75);
  Matrix projection = Projection(1.0472, 16.0 / 9.0, 0.5, 500.0);
  Matrix view_projection = Multiply(projection, view);
  Matrix inverse = Inverse(view_projection);

  // The ray through this share of the view, as long as it takes to reach the far plane.
  [[nodiscard]] std::array<double, 3> Ray(double x, double y) const {
    const auto far_point = Transform(inverse, {(2.0 * x) - 1.0, 1.0 - (2.0 * y), 1.0, 1.0});
    return {far_point[0] / far_point[3], (far_point[1] / far_point[3]) - CAMERA_HEIGHT, far_point[2] / far_point[3]};
  }
};

enum class Undrawn : uint8_t { FAR_PURPLE, NEAR_GREEN };
// What the water's shaders read of the screen, in the top-left part of pictures for a `target`.
struct Screen {
  Size target;
  Size view;
  ComPtr<ID3D11ShaderResourceView> depth;     // the device's
  ComPtr<ID3D11ShaderResourceView> distance;  // from the camera, metres
  ComPtr<ID3D11ShaderResourceView> bed;       // half size, its drawn part rounded down (the game's pass D55E2177)
  ComPtr<ID3D11ShaderResourceView> overlay;
  ComPtr<ID3D11ShaderResourceView> normals;
};

// `bed_waves`: the bed's colour across the view, in radians.
static Screen MakeScreen(const Camera& camera, Size target, Size view, Undrawn undrawn, double bed_waves = 90.0) {
  const bool near_green = undrawn == Undrawn::NEAR_GREEN;
  const auto made = [](Size size, Size drawn, size_t parts, std::array<float, 4> beside, const auto& value) {
    std::vector<float> values(size_t{size.width} * size.height * parts);
    for (size_t y = 0; y < size.height; ++y) {
      for (size_t x = 0; x < size.width; ++x) {
        const std::array<float, 4> texel = (x < drawn.width && y < drawn.height ? value((double(x) + 0.5) / drawn.width, (double(y) + 0.5) / drawn.height) : beside);
        std::copy_n(texel.begin(), parts, &values[((y * size.width) + x) * parts]);
      }
    }
    return values;
  };
  const auto waves = [](double phase, double scale, double across = 90.0) {
    return [=](double x, double y) {
      return std::array<float, 4>{static_cast<float>(scale * (0.5 + (0.45 * std::sin((across * x) + phase) * std::cos(20.0 * y)))),
                                  static_cast<float>(scale * (0.5 + (0.45 * std::cos((60.0 * y) + (15.0 * x) + phase)))),
                                  static_cast<float>(scale * (0.5 + (0.45 * std::sin((50.0 * (x + y)) + phase)))),
                                  static_cast<float>(scale * (0.55 + (0.4 * std::sin((70.0 * x) + (25.0 * y) + phase))))};
    };
  };
  // How far along its ray the bed lies, 2.7 m under the water to 0.3 m over it.
  const auto along = [&](const std::array<double, 3>& ray, double x, double y) { return (CAMERA_HEIGHT + 1.2 + (1.5 * std::sin(42.4 * x) * std::cos(31.4 * y))) / -ray[1]; };
  const auto device_depth = [&](double x, double y) {
    const auto ray = camera.Ray(x, y);
    const double t = along(ray, x, y);
    const auto clip = Transform(camera.view_projection, {t * ray[0], CAMERA_HEIGHT + (t * ray[1]), t * ray[2], 1.0});
    return std::array<float, 4>{static_cast<float>(clip[2] / clip[3])};
  };
  const auto distance = [&](double x, double y) {
    const auto ray = camera.Ray(x, y);
    return std::array<float, 4>{static_cast<float>(along(ray, x, y) * std::hypot(ray[0], ray[1], ray[2]))};
  };
  const Size half = {target.width / 2, target.height / 2};
  const Size half_drawn = {view.width / 2, view.height / 2};
  const std::array<float, 4> beside_bed = (near_green ? std::array<float, 4>{0.f, 60.f, 0.f, 0.f} : std::array<float, 4>{60.f, 0.f, 60.f, 4.f});
  constexpr auto COLOUR = DXGI_FORMAT_R32G32B32A32_FLOAT;
  return {.target = target,
          .view = view,
          .depth = Picture(target, DXGI_FORMAT_R32_FLOAT, 1, false, made(target, view, 1, {near_green ? 0.3f : 0.99999f}, device_depth)),
          .distance = Picture(target, DXGI_FORMAT_R32_FLOAT, 1, false, made(target, view, 1, {near_green ? 1.f : 400.f}, distance)),
          .bed = Picture(half, COLOUR, 1, false, made(half, half_drawn, 4, beside_bed, waves(0.0, 1.0, bed_waves))),
          .overlay = Picture(half, COLOUR, 1, false, made(half, half_drawn, 4, {0.1f, 0.1f, 0.1f, 0.1f}, waves(2.0, 0.3))),
          .normals = Picture(target, COLOUR, 1, false, made(target, view, 4, {0.5f, 0.5f, 0.5f, 0.5f}, waves(4.0, 1.0)))};
}

// A constant's value by its name, the same on every run: .2 to .8 with an even seed, .02 to 2 with an odd one.
static float ByName(std::string_view name, size_t word, uint32_t seed) {
  uint32_t hash = 2166136261u;
  for (const char letter : std::format("{}/{}/{}", name, word, seed)) hash = (hash ^ static_cast<uint8_t>(letter)) * 16777619u;
  const float share = static_cast<float>((hash >> 4) % 1000) / 1000.f;
  return seed % 2 == 0 ? 0.2f + (0.6f * share) : 0.02f * std::pow(100.f, share);
}

static void FillConstant(std::vector<float>* values, std::string_view name, D3D_SHADER_VARIABLE_TYPE type, UINT offset, UINT bytes, uint32_t seed) {
  std::string lower(name);
  std::ranges::transform(lower, lower.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  const auto holds = [&](std::string_view part) { return lower.find(part) != std::string::npos; };
  for (size_t word = 0; word < bytes / 4; ++word) {
    float value = ByName(name, word, seed);
    if (type != D3D_SVT_FLOAT || holds("environment_indices")) {
      value = 0.f;  // no switch, no count of a loop out of a random number
    } else if (holds("environment_count") || holds("environment_weights") || holds("overscan")) {
      value = 1.f;
    } else if (holds("bounds")) {
      value = (word % 4 > 1 ? 100.f : -100.f);
    } else if (holds("depth_max")) {
      value *= 400.f;
    } else if (holds("distance") || holds("water_depth") || holds("refraction_depth") || holds("fade_dist")) {
      value *= 40.f;
    }
    (*values)[(offset / 4) + word] = value;
  }
}

struct DrawnInto {
  std::array<ComPtr<ID3D11Texture2D>, 4> textures;
  std::array<ComPtr<ID3D11RenderTargetView>, 4> views;
};
struct Kept {
  std::map<std::string, ComPtr<ID3D11ShaderResourceView>> textures;  // by their name and the set of constants
  std::map<uint32_t, ComPtr<ID3D11VertexShader>> vertex_shaders;
  std::map<std::pair<UINT, UINT>, DrawnInto> targets;  // by their size
};
static Kept kept;

// The water's sheet for the inputs that `reflection` (a pixel shader of the game's) reads: corner[k] its corner's place and view depth.
static ComPtr<ID3D11VertexShader> SheetShader(ID3D11ShaderReflection* reflection, uint32_t hash) {
  constexpr std::array<uint32_t, 7> PLACE_IN_3 = {0xE3CA2AAE, 0x598DB0CE, 0x2DD3026D, 0xE7FC60E9, 0xE668E3BD, 0xEB1CCC82, 0x928CB5E0};
  const UINT place = (std::ranges::find(PLACE_IN_3, hash) != PLACE_IN_3.end() ? 3 : (hash == 0x88AC7B3D || hash == 0x7973A4E1 ? 0 : 1));
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<D3D11_SIGNATURE_PARAMETER_DESC> inputs(desc.InputParameters);
  std::set<UINT> flat;  // registers with a whole number in them: one kind of interpolation a register
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    reflection->GetInputParameterDesc(index, &inputs[index]);
    if (inputs[index].ComponentType != D3D_REGISTER_COMPONENT_FLOAT32) flat.insert(inputs[index].Register);
  }
  std::string members;
  std::string lines;
  for (const auto& input : inputs) {
    const std::string_view name = input.SemanticName;
    if (name.starts_with("SV_")) continue;
    const int parts = std::popcount(static_cast<uint32_t>(input.Mask));
    const bool number = input.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32;
    const bool coordinate = name == "TEXCOORD";
    const std::string type = std::format("{}{}", number ? "float" : "uint", parts);
    const std::string member = std::format("{}{}", name, input.SemanticIndex);
    std::string value = "float4(.7, .6, .8, .9)";
    if (!number) {
      value = "uint4(0, 0, 0, 0)";
    } else if (coordinate && input.SemanticIndex == place) {
      value = "corner[k]";
    } else if (coordinate && (input.SemanticIndex == 0 || input.SemanticIndex == 2 || input.SemanticIndex == 9)) {
      value = "float4(corner[k].xz * .37, corner[k].zx * .21)";
    } else if (coordinate && input.SemanticIndex == 3) {
      value = "float4(1, 0, 0, 1)";
    } else if (coordinate && input.SemanticIndex == 4) {
      value = "float4(0, 0, 1, 1)";
    } else if (coordinate || name == "NORMAL") {
      value = "float4(0, 1, 0, 1)";
    }
    members += std::format("{}{} m_{} : {}; ", flat.contains(input.Register) ? "nointerpolation " : "", type, member, member);
    lines += std::format("o.m_{} = ({}){}.{}; ", member, type, value, std::string_view("xyzw").substr(0, static_cast<size_t>(parts)));
  }
  const std::string source = std::format(
      "cbuffer sheet : register(b0) {{ float4 corner[4]; }}; struct O {{ float4 position : SV_Position; {}}};"
      "O main(uint id : SV_VertexID) {{ O o; const uint order[6] = {{0, 1, 2, 2, 1, 3}}; const uint k = order[id];"
      "o.position = float4(float2(k & 1, k >> 1) * float2(2, -2) + float2(-1, 1), .5, 1) * corner[k].w; {}return o; }}",
      members, lines);
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  ComPtr<ID3D11VertexShader> shader;
  const bool made = SUCCEEDED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, &errors))
                    && SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader));
  CHECK(made, "part 16, %08X: its vertex shader: %s", hash, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
  return shader;
}

// `code`, a pixel shader made out of the game's `game`, over the water of `screen`, the bed's sampler wrapping or clamping: its targets'
// views; empty: refused by the runtime.
static Targets Draw(const Code& code, const Code& game, uint32_t hash, const Camera& camera, const Screen& screen, uint32_t seed, bool wraps = false) {
  context->ClearState();
  context->Flush();
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11ShaderReflection> reflection;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader)) || FAILED(D3DReflect(game.data(), game.size(), IID_PPV_ARGS(&reflection)))) return {};
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  constexpr auto COLOUR = DXGI_FORMAT_R32G32B32A32_FLOAT;
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bound = {};
    reflection->GetResourceBindingDesc(index, &bound);
    const std::string_view name = bound.Name;
    ComPtr<ID3D11ShaderResourceView> view;
    if (bound.Type == D3D_SIT_CBUFFER) {
      auto* block = reflection->GetConstantBufferByName(bound.Name);
      D3D11_SHADER_BUFFER_DESC desc = {};
      block->GetDesc(&desc);
      std::vector<float> values(desc.Size / 4);
      for (UINT variable = 0; variable < desc.Variables && name != "camera"; ++variable) {
        D3D11_SHADER_VARIABLE_DESC constant = {};
        D3D11_SHADER_TYPE_DESC type = {};
        block->GetVariableByIndex(variable)->GetDesc(&constant);
        block->GetVariableByIndex(variable)->GetType()->GetDesc(&type);
        FillConstant(&values, constant.Name, type.Type, constant.StartOffset, constant.Size, seed);
      }
      if (name == "camera") {
        auto constants = CameraBuffer({0.0, CAMERA_HEIGHT, 0.0}, camera.view, camera.projection, 0.5f, 500.f, screen.target.width, screen.target.height);
        constants[35 * 4] = 1.5f;
        constants[42 * 4] = 0.5f;  // g_camera_temp0: 88AC7B3D's share of the bed
        const auto width = static_cast<float>(screen.view.width);
        const auto height = static_cast<float>(screen.view.height);
        const std::array<float, 4> dimensions = {width, height, 1.f / width, 1.f / height};
        std::ranges::copy(dimensions, constants.begin() + (39 * 4));
        values.assign(constants.begin(), constants.end());
      }
      const auto buffer = ConstantBuffer(values.data(), static_cast<UINT>(values.size() * 4));
      context->PSSetConstantBuffers(bound.BindPoint, 1, buffer.GetAddressOf());
    } else if (bound.Type == D3D_SIT_SAMPLER) {
      const bool compares = (bound.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
      const bool clamps = name.find("overlay_colour") != std::string_view::npos || (name.find("refraction") != std::string_view::npos && !wraps);
      const auto address = (clamps ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP);
      const D3D11_SAMPLER_DESC desc = {.Filter = (compares ? D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR), .AddressU = address, .AddressV = address,
                                       .AddressW = address, .ComparisonFunc = (compares ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_NEVER), .MaxLOD = D3D11_FLOAT32_MAX};
      ComPtr<ID3D11SamplerState> sampler;
      device->CreateSamplerState(&desc, &sampler);
      context->PSSetSamplers(bound.BindPoint, 1, sampler.GetAddressOf());
    } else if (bound.Type == D3D_SIT_STRUCTURED) {
      auto* element = reflection->GetConstantBufferByName(bound.Name)->GetVariableByIndex(0);
      D3D11_SHADER_VARIABLE_DESC whole = {};
      D3D11_SHADER_TYPE_DESC type = {};
      element->GetDesc(&whole);
      element->GetType()->GetDesc(&type);
      std::vector<float> values(whole.Size / 4);
      for (UINT member = 0; member < type.Members; ++member) {
        D3D11_SHADER_TYPE_DESC own = {};
        element->GetType()->GetMemberTypeByIndex(member)->GetDesc(&own);
        D3D11_SHADER_TYPE_DESC next = {.Offset = whole.Size};
        if (member + 1 < type.Members) element->GetType()->GetMemberTypeByIndex(member + 1)->GetDesc(&next);
        FillConstant(&values, element->GetType()->GetMemberTypeName(member), own.Type, own.Offset, next.Offset - own.Offset, seed);
      }
      view = BufferView(values.data(), whole.Size, whole.Size);
    } else if (name == "gbuffer_channel_4_texture") {
      view = screen.depth;
    } else if (name == "t_depth_r32f_texture") {
      view = screen.distance;
    } else if (name == "g_refraction_texture" || name == "t_terrain_refraction") {
      view = screen.bed;
    } else if (name.starts_with("sea_overlay_") || name == "t_ssao") {
      view = screen.overlay;
    } else if (name == "t_gbuffer_normals_copy") {
      view = screen.normals;
    } else {
      auto& texture = kept.textures[std::format("{}/{}", name, seed)];
      if (!texture) {
        switch (bound.Dimension) {
          case D3D_SRV_DIMENSION_TEXTURECUBEARRAY: texture = Picture({4, 4}, COLOUR, 6, true, std::vector<float>(64, 0.4f)); break;
          case D3D_SRV_DIMENSION_TEXTURE2DARRAY:   texture = Picture({8, 8}, COLOUR, 4, false, std::vector<float>(256, 1.f)); break;
          case D3D_SRV_DIMENSION_TEXTURE2D:        {
            // A normal map's or a colour's: waves that close at the texture's ends.
            std::vector<float> texels(64 * 64 * 4);
            const double phase = 6.0 * ByName(name, seed, 0);
            for (size_t texel = 0; texel < texels.size() / 4; ++texel) {
              const double x = 2.0 * 3.14159265358979 * double(texel % 64) / 64.0;
              const double y = 2.0 * 3.14159265358979 * double(texel / 64) / 64.0;
              const std::array<double, 4> value = {0.5 + (0.22 * std::sin(x + phase)), 0.5 + (0.22 * std::cos(y + phase)), 0.85 + (0.1 * std::sin(x + y)), 0.5 + (0.2 * std::cos(x - y + phase))};
              std::ranges::transform(value, &texels[texel * 4], [](double part) { return static_cast<float>(part); });
            }
            texture = Picture({64, 64}, COLOUR, 1, false, texels);
            break;
          }
          case D3D_SRV_DIMENSION_TEXTURE3D: {
            const std::vector<float> texels(4 * 4 * 4 * 4, 0.3f);
            const D3D11_TEXTURE3D_DESC desc = {.Width = 4, .Height = 4, .Depth = 4, .MipLevels = 1, .Format = COLOUR, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
            const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = 64, .SysMemSlicePitch = 256};
            ComPtr<ID3D11Texture3D> volume;
            device->CreateTexture3D(&desc, &data, &volume);
            device->CreateShaderResourceView(volume.Get(), nullptr, &texture);
            break;
          }
          default: CHECK(false, "part 16, %08X: %s has a form this test doesn't know (%d)", hash, bound.Name, static_cast<int>(bound.Dimension));
        }
      }
      view = texture;
    }
    if (view) context->PSSetShaderResources(bound.BindPoint, 1, view.GetAddressOf());
  }
  auto& sheet = kept.vertex_shaders[hash];
  if (!sheet) sheet = SheetShader(reflection.Get(), hash);
  std::array<std::array<float, 4>, 4> corners = {};
  for (size_t k = 0; k < corners.size(); ++k) {
    const auto ray = camera.Ray(double(k & 1), double(k >> 1));
    const double t = CAMERA_HEIGHT / -ray[1];
    const auto place = Transform(camera.view, {t * ray[0], 0.0, t * ray[2], 1.0});
    corners[k] = {static_cast<float>(t * ray[0]), 0.f, static_cast<float>(t * ray[2]), static_cast<float>(place[2])};
  }
  const auto sheet_constants = ConstantBuffer(corners.data(), sizeof(corners));
  context->VSSetConstantBuffers(0, 1, sheet_constants.GetAddressOf());
  context->VSSetShader(sheet.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> raster;
  device->CreateRasterizerState(&raster_desc, &raster);
  context->RSSetState(raster.Get());
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(screen.view.width), .Height = static_cast<float>(screen.view.height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);

  D3D11_TEXTURE2D_DESC desc = {.Width = screen.target.width, .Height = screen.target.height, .MipLevels = 1, .ArraySize = 1, .Format = COLOUR, .SampleDesc = {.Count = 1},
                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  auto& into = kept.targets[{desc.Width, desc.Height}];
  std::array<ID3D11RenderTargetView*, 4> targets = {};
  for (size_t slot = 0; slot < targets.size(); ++slot) {
    constexpr std::array<float, 4> CLEAR = {-7.f, -7.f, -7.f, -7.f};
    if (!into.views[slot]) {
      CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &into.textures[slot])) && SUCCEEDED(device->CreateRenderTargetView(into.textures[slot].Get(), nullptr, &into.views[slot])), "part 16: a target");
    }
    targets[slot] = into.views[slot].Get();
    context->ClearRenderTargetView(targets[slot], CLEAR.data());
  }
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  context->Draw(6, 0);
  context->ClearState();
  desc.Width = screen.view.width;
  desc.Height = screen.view.height;
  desc.BindFlags = 0;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Targets drawn;
  for (size_t slot = 0; slot < std::min<size_t>(shader_desc.OutputParameters, targets.size()); ++slot) {
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, &staging);
    const D3D11_BOX box = {.right = desc.Width, .bottom = desc.Height, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, into.textures[slot].Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    auto& values = drawn.emplace_back(size_t{desc.Width} * desc.Height * 4);
    for (size_t y = 0; y < desc.Height; ++y) {
      std::memcpy(&values[y * desc.Width * 4], static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), size_t{desc.Width} * 16);
    }
    context->Unmap(staging.Get(), 0);
  }
  return drawn;
}

// Pixels of the first `columns` x `rows` of a `width` wide view with a value that `unlike` says so of; all of them when a picture is missing.
template <typename Unlike>
static size_t Pixels(const Targets& a, const Targets& b, size_t width, size_t columns, size_t rows, const Unlike& unlike) {
  if (a.empty() || a.size() != b.size()) return columns * rows;
  size_t pixels = 0;
  for (size_t y = 0; y < rows; ++y) {
    for (size_t x = 0; x < columns; ++x) {
      bool found = false;
      for (size_t slot = 0; slot < a.size(); ++slot) {
        for (size_t at = ((y * width) + x) * 4, part = 0; part < 4; ++part) found = found || unlike(a[slot][at + part], b[slot][at + part]);
      }
      pixels += (found ? 1 : 0);
    }
  }
  return pixels;
}

static size_t OtherBits(const Targets& a, const Targets& b, Size view) {
  return Pixels(a, b, view.width, view.width, view.height, [](float one, float other) { return std::bit_cast<uint32_t>(one) != std::bit_cast<uint32_t>(other); });
}

// In percent of the pixels that no bend leaves the view from.
static double Apart(const Targets& ours, const Targets& reference, Size view) {
  const size_t columns = view.width * 92 / 100;
  const size_t rows = view.height * 92 / 100;
  const size_t pixels = Pixels(ours, reference, view.width, columns, rows, [](float one, float right) {
    return !(std::fabs(one - right) <= (0.01f * std::fabs(right)) + 0.002f) && !(std::isnan(one) && std::isnan(right));
  });
  return 100.0 * double(pixels) / double(columns * rows);
}

static void TestDraws(const std::string& pack) {
  namespace action = renodx::utils::command_action;
  mock::Device owner;
  owner.native = device;
  mock::CommandList commands;
  commands.owner = &owner;
  commands.native = context;
  bend::battle_water_rows = [](std::span<const uint8_t> code, uint32_t) {
    int sites = 0;
    return water_text::PatchWaterScaleLine(code, &sites);
  };
  D3D11_TEXTURE2D_DESC desc = {.Width = TARGET.width, .Height = TARGET.height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateTexture2D(&desc, nullptr, &target);
  device->CreateRenderTargetView(target.Get(), nullptr, &target_view);
  for (const uint32_t hash : {0x034010C4u, 0x2076D289u, 0x88AC7B3Du}) {
    const Code code = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, hash));
    ComPtr<ID3D11PixelShader> game;
    CHECK(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &game)), "%08X", hash);
    const reshade::api::shader_desc shader_desc = {.code = code.data(), .code_size = code.size()};
    const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = const_cast<reshade::api::shader_desc*>(&shader_desc)};
    renodx::utils::pipeline::PipelineInfo info = {.pipeline = {reinterpret_cast<uint64_t>(game.Get())}, .device = &owner};
    info.shader_details.push_back({.subobject_index = 0, .shader_hash = hash, .stage = reshade::api::pipeline_stage::pixel_shader});
    bend::OnInitPipeline(&info, 1, &subobject);
    // Whether this view's draw gets another shader than the game's.
    const auto swapped = [&](float width, float height) {
      const D3D11_VIEWPORT viewport = {.Width = width, .Height = height, .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
      context->PSSetShader(game.Get(), nullptr, 0);
      action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands};
      command.matched_shader_hash = hash;
      const auto result = bend::OnDraw(command);
      ComPtr<ID3D11PixelShader> drawing;
      context->PSGetShader(&drawing, nullptr, nullptr);
      if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
      ComPtr<ID3D11PixelShader> after;
      context->PSGetShader(&after, nullptr, nullptr);
      CHECK(after == game, "%08X: the game's shader is not back after its draw", hash);
      return drawing != game;
    };
    const bool whole = swapped(3840.f, 2160.f);
    const bool half = swapped(1920.f, 1080.f);
    const bool almost = swapped(3839.f, 2160.f);
    bend::OnDestroyDevice(&owner);
    const bool copy_gone = !bend::copies.at(hash).shader && !bend::copies.at(hash).device;
    const bool again = swapped(2560.f, 1440.f);
    std::printf("below 100%%, draw of %08X: ours at 100, 50, 99.97 %% and after a device's end: %d %d %d %d (want 0 1 1 1), the copy let go at its end %d\n", hash, whole, half, almost, again, copy_gone);
    CHECK(!whole, "%08X: at 100 %% not the game's own shader", hash);
    CHECK(half && again, "%08X: below 100 %% not ours", hash);
    CHECK(almost, "%08X: PLANTED one pixel less passes as 100 %%", hash);
    CHECK(copy_gone, "%08X: the copy outlives its device", hash);
  }
  context->ClearState();
  bend::copies.clear();
}

static void Test(const std::string& pack) {
  constexpr double SAME_BAR = 0.1;     // % of the pixels
  constexpr double CONTROL_BAR = 1.0;  // % of the pixels
  constexpr uint32_t SEEDS = 8;
  constexpr Size STRETCHED = {1920, 720};
  constexpr Size HALF = {1920, 1080};
  constexpr Size ODD = {2227, 1252};
  const Camera camera;
  std::map<uint32_t, Code> games;
  for (const auto& hashes : {std::span<const uint32_t>(WATERS), std::span<const uint32_t>(BATTLE_WATERS), std::span<const uint32_t>(STILL_WATERS), std::span<const uint32_t>(DEPTH_READS)}) {
    for (const uint32_t hash : hashes) {
      games[hash] = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, hash));
      CHECK(renodx::utils::hash::ComputeCRC32(games[hash].data(), games[hash].size()) == hash, "%08X: not the game's file", hash);
    }
  }

  // A. The count.
  std::map<uint32_t, Code> bent;
  std::map<uint32_t, Code> moved;
  size_t short_table = 0;
  size_t other_operands = 0;
  size_t held = 0;
  for (const auto& hashes : {std::span<const uint32_t>(WATERS), std::span<const uint32_t>(BATTLE_WATERS), std::span<const uint32_t>(STILL_WATERS)}) {
    for (const uint32_t hash : hashes) {
      if (Code code = Bent(games[hash], hash); !code.empty()) {
        held += Holds(code).size();
        bent[hash] = std::move(code);
      }
      const auto rows = std::span(bend::READS).subspan(1);
      const auto row = std::ranges::find(rows, hash, &bend::BedRead::hash);
      short_table += (row != rows.end() ? 1 : 0);
      bend::BedRead other = *std::ranges::find(bend::READS, hash, &bend::BedRead::hash);
      ++other.bend;
      const bool bend_refused = other.form == bend::Form::STILL || bend::Patch(games[hash], other).empty();
      --other.bend;
      ++other.still;
      other_operands += (bend_refused && bend::Patch(games[hash], other).empty() ? 1 : 0);
    }
  }
  for (const uint32_t hash : DEPTH_READS) {
    if (Code code = DepthMoved(games[hash], hash); !code.empty()) moved[hash] = std::move(code);
    other_operands += (depth::Patch(games[hash], std::ranges::find(depth::READS, hash, &depth::Read::hash)->at + 1).empty() ? 1 : 0);
  }
  std::printf("below 100%%: %zu of 28 waters (%zu of 34 reads without a bend held) and %zu of 5 depth reads patched; PLANTED a row less: %zu of 28, another row's operands or place: %zu of 33 refused\n", bent.size(),
              held, moved.size(), short_table, other_operands);
  CHECK(bent.size() == 28 && bend::READS.size() == 28 && held == 34, "%zu waters, %zu reads held", bent.size(), held);
  CHECK(moved.size() == 5 && depth::READS.size() == 5, "%zu depth reads", moved.size());
  CHECK(short_table == 27 && other_operands == 33, "PLANTED in the tables passes");
  // The plain rivers as the game gets them: the depth's read as they are created, the bend out of those bytes.
  std::map<uint32_t, Code> bent_alone;
  for (const uint32_t hash : {0x9568DAF1u, 0x9A3034F3u}) {
    bent_alone[hash] = bent[hash];
    bent[hash] = Bent(moved[hash], hash);
    CHECK(!bent[hash].empty(), "%08X: the bend not found behind the depth's cure", hash);
  }
  for (const uint32_t hash : BATTLE_WATERS) {
    int sites = 0;
    bent[hash] = water_text::PatchWaterScaleLine(bent[hash], &sites);
    CHECK(!bent[hash].empty(), "%08X: water_effects' line not found behind the bend's cure", hash);
  }

  // B. The same bed.
  {
    const Screen stretched = MakeScreen(camera, TARGET, STRETCHED, Undrawn::FAR_PURPLE);
    const Screen stretched_whole = MakeScreen(camera, STRETCHED, STRETCHED, Undrawn::FAR_PURPLE);
    // The battle waters' four reads stand .003 of the view around their own: a bed with waves as narrow.
    constexpr double NARROW = 900.0;
    const Screen half = MakeScreen(camera, TARGET, HALF, Undrawn::FAR_PURPLE, NARROW);
    const Screen half_whole = MakeScreen(camera, HALF, HALF, Undrawn::FAR_PURPLE, NARROW);
    for (const auto& [hash, code] : bent) {
      if (std::ranges::find(STILL_WATERS, hash) != STILL_WATERS.end()) continue;
      const bool battle = std::ranges::find(BATTLE_WATERS, hash) != BATTLE_WATERS.end();
      const Screen& below = (battle ? half : stretched);
      const Screen& whole = (battle ? half_whole : stretched_whole);
      const Code& game = games[hash];
      // A battle water's sampler reads its tiled waves too: it wraps.
      const auto apart = [&](const Code& drawn, const Targets& reference, uint32_t seed) { return Apart(Draw(drawn, game, hash, camera, below, seed, battle), reference, below.view); };
      // A battle water below 100% today: water_effects' line alone.
      int sites = 0;
      const Code today = (battle ? water_text::PatchWaterScaleLine(game, &sites) : game);
      uint32_t seed = 0;
      Targets reference = Draw(game, game, hash, camera, whole, seed, battle);
      double control = apart(today, reference, seed);
      while (control < CONTROL_BAR && ++seed < SEEDS) {
        reference = Draw(game, game, hash, camera, whole, seed, battle);
        control = apart(today, reference, seed);
      }
      seed = std::min(seed, SEEDS - 1);
      const double ours = apart(code, reference, seed);
      std::printf("below 100%%, bed of %08X at %u x %u of 3840 x 2160: %.4f %% of the pixels apart from the game's at 100 %%; CONTROL the game's own there %.2f %% (constants %u)\n", hash, below.view.width,
                  below.view.height, ours, control, seed);
      CHECK(ours <= SAME_BAR, "%08X: the bed is not where it is at 100 %%: %.4f %%", hash, ours);
      CHECK(control >= CONTROL_BAR, "%08X: CONTROL no set of constants shows the bend", hash);
      const auto planted = [&](const char* fault, const Code& drawn) {
        CHECK(!drawn.empty(), "%08X: PLANTED %s: not made", hash, fault);
        const double share = apart(drawn, reference, seed);
        std::printf("  PLANTED %s: %.2f %%\n", fault, share);
        CHECK(share >= CONTROL_BAR, "%08X: PLANTED %s passes", hash, fault);
      };
      if (battle) {
        planted("the factor g_screen_size.zw left out",
                Planted(
                    code, [](std::span<const uint32_t> words) { return words.size() == 8 && words[5] == 0x00208AA6 && words[7] == 37; },
                    [](std::vector<uint32_t>* tokens, size_t at) { Erase(tokens, at, 8); }));
      } else {
        planted("the factor g_screen_size.zw left out", PlantedBend(code, Fault::SIZE));
        planted("x and y swapped", PlantedBend(code, Fault::SWAPPED));
      }
      if (const auto alone = bent_alone.find(hash); alone != bent_alone.end()) planted("the depth's cure left out", alone->second);
    }
    // D. The depth reads without a bend.
    for (const uint32_t hash : {0x71260869u, 0x7973A4E1u, 0xDE836EF9u}) {
      const Code& game = games[hash];
      const auto moved_again = [](const Code& code, uint32_t constant) {
        return [&code, constant](const auto& edit) {
          return Planted(code, [constant](std::span<const uint32_t> words) { return words.size() == 8 && words[0] == (dxbc::OP_MUL | (8u << 24)) && words[2] == words[4] && words[7] == constant; }, edit);
        };
      };
      const Code swapped = moved_again(moved[hash], 37)([](std::vector<uint32_t>* tokens, size_t at) { (*tokens)[at + 5] ^= 0x550; });
      const Code exchanged = moved_again(moved[hash], 37)([](std::vector<uint32_t>* tokens, size_t at) { std::swap((*tokens)[at + 7], (*tokens)[at - 1]); });
      CHECK(!swapped.empty() && !exchanged.empty(), "%08X: PLANTED not made", hash);
      for (const auto& [below, whole] : {std::pair(&stretched, &stretched_whole), std::pair(&half, &half_whole)}) {
        uint32_t seed = 0;
        Targets reference = Draw(game, game, hash, camera, *whole, seed);
        const auto other = [&](const Code& code) { return OtherBits(Draw(code, game, hash, camera, *below, seed), reference, below->view); };
        size_t control = other(game);
        const size_t enough = size_t{below->view.width} * below->view.height / 100;
        while (control < enough && ++seed < SEEDS) {
          reference = Draw(game, game, hash, camera, *whole, seed);
          control = other(game);
        }
        seed = std::min(seed, SEEDS - 1);
        const size_t ours = other(moved[hash]);
        const size_t components = other(swapped);
        const size_t constants = other(exchanged);
        std::printf("below 100%%, depth behind %08X at %u x %u: %zu pixels not the game's bits at 100 %%; CONTROL the game's own %zu (constants %u); PLANTED z and w swapped %zu, the constants swapped %zu\n", hash,
                    below->view.width, below->view.height, ours, control, seed, components, constants);
        CHECK(ours == 0, "%08X: %zu pixels", hash, ours);
        CHECK(control >= enough, "%08X: CONTROL no set of constants shows the depth behind", hash);
        CHECK(components >= enough && constants >= enough, "%08X: PLANTED %zu %zu", hash, components, constants);
      }
    }
  }
  for (const Size size : {TARGET, Size{3440, 1440}, Size{2560, 1440}}) {
    const Screen whole = MakeScreen(camera, size, size, Undrawn::FAR_PURPLE);
    for (const uint32_t hash : DEPTH_READS) {
      // Three times, in turn with the game's: four runs of one program had 4,560, 4,256, 960 and 0 pixels of 7973A4E1 apart in a single draw
      // each, in blocks of 16 (cause open). What the patch does is the same in every draw, so a pixel counts that is apart in all three,
      // from the game's first picture (which may be the odd one) and from the one drawn next.
      const Targets reference = Draw(games[hash], games[hash], hash, camera, whole, 0);
      std::vector<uint8_t> every(size_t{size.width} * size.height, 1);
      std::array<size_t, 3> ours_apart = {};
      std::array<size_t, 3> game_apart = {};
      for (size_t round = 0; round < ours_apart.size(); ++round) {
        const Targets ours = Draw(moved[hash], games[hash], hash, camera, whole, 0);
        const Targets again = Draw(games[hash], games[hash], hash, camera, whole, 0);
        const bool drawn = !ours.empty() && ours.size() == reference.size() && again.size() == reference.size();
        CHECK(drawn, "%08X at 100 %%: no picture", hash);
        size_t shown = 0;
        for (size_t pixel = 0; pixel < every.size() && drawn; ++pixel) {
          bool apart = false;
          bool apart_again = false;
          for (size_t slot = 0; slot < ours.size(); ++slot) {
            apart = apart || std::memcmp(&ours[slot][pixel * 4], &reference[slot][pixel * 4], 16) != 0;
            apart_again = apart_again || std::memcmp(&ours[slot][pixel * 4], &again[slot][pixel * 4], 16) != 0;
          }
          if (!apart || !apart_again) every[pixel] = 0;
          if (apart && ours_apart[round]++ % 500 == 0 && shown++ < 6) {
            std::printf("  round %zu, pixel %zu, %zu:", round, pixel % size.width, pixel / size.width);
            for (size_t slot = 0; slot < ours.size(); ++slot) {
              for (size_t part = 0; part < 4; ++part) std::printf(" %.9g (%.9g)", ours[slot][(pixel * 4) + part], reference[slot][(pixel * 4) + part]);
            }
            std::printf("\n");
          }
        }
        game_apart[round] = OtherBits(again, reference, size);
      }
      const size_t other = std::ranges::count(every, uint8_t{1});
      std::printf("depth behind %08X at 100 %%, %u x %u: %zu pixels not the game's bits in all three draws; apart from its first picture in each %zu %zu %zu, the game's own again %zu %zu %zu\n", hash, size.width, size.height, other, ours_apart[0],
                  ours_apart[1], ours_apart[2], game_apart[0], game_apart[1], game_apart[2]);
      CHECK(other == 0, "%08X at 100 %%: %zu pixels", hash, other);
    }
  }

  // C. The drawn edge.
  struct Planting {
    const char* name;
    Code code;
    bool wraps;
    bool odd_sizes_alone;
  };
  for (const Size size : {HALF, ODD}) {
    const Screen purple = MakeScreen(camera, TARGET, size, Undrawn::FAR_PURPLE);
    const Screen green = MakeScreen(camera, TARGET, size, Undrawn::NEAR_GREEN);
    for (const auto& [hash, code] : bent) {
      const auto touched = [&](const Code& drawn, uint32_t seed, bool wraps) {
        return OtherBits(Draw(drawn, games[hash], hash, camera, purple, seed, wraps), Draw(drawn, games[hash], hash, camera, green, seed, wraps), size);
      };
      std::vector<Planting> plantings = {{"the read without a bend not held", PlantedStill(code, false), false, false},
                                         {"held one pixel inside", PlantedStill(code, true), false, true}};
      if (std::ranges::find(WATERS, hash) != WATERS.end()) {
        plantings.push_back({"without the stop", PlantedBend(code, Fault::NO_STOP), false, false});
        plantings.push_back({"one pixel inside", PlantedBend(code, Fault::ONE_PIXEL), false, true});
        plantings.push_back({"without the stop at the left", PlantedBend(code, Fault::NO_LEFT_STOP), true, false});
      }
      std::map<uint32_t, size_t> ours;  // by the constants, clamping and wrapping together
      std::string planted;
      for (const auto& [name, drawn, wraps, odd_sizes_alone] : plantings) {
        const bool red = !odd_sizes_alone || size.width == ODD.width;
        CHECK(!drawn.empty(), "%08X: PLANTED %s: not made", hash, name);
        uint32_t seed = 0;
        size_t pixels = touched(drawn, seed, wraps);
        while (red && pixels == 0 && ++seed < SEEDS) pixels = touched(drawn, seed, wraps);
        seed = std::min(seed, SEEDS - 1);
        if (!ours.contains(seed)) ours[seed] = touched(code, seed, false) + touched(code, seed, true);
        planted += std::format("{} {} {}", planted.empty() ? "" : ",", name, pixels);
        CHECK((pixels > 0) == red, "%08X at %u: PLANTED %s: %zu pixels", hash, size.width, name, pixels);
      }
      size_t pixels = 0;
      for (const auto& [seed, count] : ours) pixels += count;
      std::printf("below 100%%, undrawn part under %08X at %u x %u: in %zu pixels (%zu sets of constants); PLANTED%s\n", hash, size.width, size.height, pixels, ours.size(), planted.c_str());
      CHECK(pixels == 0, "%08X: the undrawn part shows in %zu pixels", hash, pixels);
    }
  }
  kept = {};
  TestDraws(pack);
  std::printf("part 16: at most %.1f GB of memory of its own\n", tw_test::PrivateGb(true));
}

}  // namespace below_100
