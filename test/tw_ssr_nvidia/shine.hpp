/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's strength of the reflections without rays (Shine on Rough Surfaces: material_shine.hlsli MaterialShineOfFiltered, shine_table.cs),
// for tw_ssr_nvidia and tw_ssr_amd: its table against her own program and against the sum in doubles, and what the second blur makes of it, in
// closed form. N1 to N6: tests.cpp's first lines.
// NVIDIA room: looked at N\z594's review, section 1: MetalRoughSpheresNoTextures shows a finished picture with rays, no strength of its own;
// her truth for this very part is her table program, which runs here (reference.py).
#pragma once

#include "./sky.hpp"

namespace {

using Split = std::array<double, 2>;  // a and b of F0 x a + b
constexpr int SHINE_SIDE = 64;

// a and b at a view's cosine and a roughness: the mean of 1,024 draws, in doubles [RTXPT BRDFLUTGenerator.hlsl:88-130].
Split SplitSum(double n_dot_v, double roughness) {
  constexpr uint32_t DRAWS = 1024;
  const double alpha = roughness * roughness;
  const double k = alpha / 2.;
  const double side = std::sqrt(1. - n_dot_v * n_dot_v);
  const auto masking = [k](double cosine) { return cosine / (cosine * (1. - k) + k); };
  Split sum = {};
  for (uint32_t draw = 0; draw < DRAWS; ++draw) {
    double rank = 0.;
    for (uint32_t bits = draw, digit = 1; bits != 0; bits >>= 1, ++digit) rank += (bits & 1u) != 0u ? std::ldexp(1., -static_cast<int>(digit)) : 0.;
    const double cosine = std::sqrt((1. - rank) / (1. + (alpha * alpha - 1.) * rank));
    const double sine = std::sqrt(std::max(1. - cosine * cosine, 0.));
    const double v_dot_h = side * sine * std::cos(2. * std::numbers::pi * draw / DRAWS) + n_dot_v * cosine;
    const double n_dot_l = 2. * v_dot_h * cosine - n_dot_v;
    if (n_dot_l <= 0.) continue;
    const double weight = masking(n_dot_v) * masking(n_dot_l) * std::max(v_dot_h, 0.) / (cosine * n_dot_v + 1e-4);
    const double rise = std::pow(1. - std::max(v_dot_h, 0.), 5.);
    sum[0] += (1. - rise) * weight;
    sum[1] += rise * weight;
  }
  return {sum[0] / DRAWS, sum[1] / DRAWS};
}

const std::vector<Split>& TrueTable() {
  static const std::vector<Split> TABLE = [] {
    std::vector<Split> table;
    for (int y = 0; y < SHINE_SIDE; ++y) {
      for (int x = 0; x < SHINE_SIDE; ++x) table.push_back(SplitSum((x + 0.5) / SHINE_SIDE, (y + 0.5) / SHINE_SIDE));
    }
    return table;
  }();
  return TABLE;
}

// The strength in one colour: F0 x a + b, x her many bounces [DeferredLightingCombine.hlsl:73, :90-101], b fading out under an F0 of 0.02 in green [DLSS-RR
// guide, EnvBRDFApprox2]; the table read between its texels, held at its ends.
double TrueShine(double f0, double f0_green, double n_dot_v, double roughness) {
  const auto place = [](double value) { return std::clamp(value * SHINE_SIDE - 0.5, 0., SHINE_SIDE - 1.); };
  const std::array<double, 2> at = {place(n_dot_v), place(roughness)};
  const std::array<int, 2> corner = {std::min(static_cast<int>(at[0]), SHINE_SIDE - 2), std::min(static_cast<int>(at[1]), SHINE_SIDE - 2)};
  Split split = {};
  for (int k = 0; k < 2; ++k) {
    for (int index = 0; index < 4; ++index) {
      const double across = (index & 1) != 0 ? at[0] - corner[0] : 1. - (at[0] - corner[0]);
      const double down = (index >> 1) != 0 ? at[1] - corner[1] : 1. - (at[1] - corner[1]);
      split[k] += across * down * TrueTable()[static_cast<size_t>(corner[1] + (index >> 1)) * SHINE_SIDE + corner[0] + (index & 1)][k];
    }
  }
  const double lost = 1. - split[0] - split[1];
  const double average = f0 + (1. - f0) / 21.;
  return (f0 * split[0] + std::min(50. * f0_green, 1.) * split[1]) * (1. + average * lost / (1. - lost * average));
}

// N1.
void TestShineTable() {
  const Surface table = Storage(SHINE_SIDE, SHINE_SIDE, DXGI_FORMAT_R16G16_FLOAT);
  const auto constants = Constants(std::array<uint32_t, 4>{SHINE_SIDE, 1024u, 0u, 0u});  // hers
  const auto fill = [&](ID3D11ComputeShader* shader) {
    Dispatch(shader, {constants.Get()}, {}, {table.uav.Get()}, SHINE_SIDE, SHINE_SIDE);
    std::vector<Split> splits;
    for (const auto& texel : Read<std::array<uint16_t, 2>>(table.srv.Get())) splits.push_back({Half(texel[0]), Half(texel[1])});
    return splits;
  };
  const auto off = [](const std::vector<Split>& a, const std::vector<Split>& b) {
    double worst = 0.;
    for (size_t index = 0; index < a.size(); ++index) {
      for (int k = 0; k < 2; ++k) worst = Worst(worst, std::abs(a[index][k] - b[index][k]));
    }
    return worst;
  };
  // Her program loses draws where a narrow lobe's cosine rounds to over 1 (no number under the root, which her max() makes 0): told, not judged.
  // Ours is held against it with that one root kept at 0 or above (reference.py).
  const auto of_hers = [&](const char* name) {
    const auto code = ReadFile(reference_folder + "/" + name);
    return fill(Compute(code.data(), code.size()).Get());
  };
  const auto hers = of_hers("hers_table_kept.cso");
  const auto bare = of_hers("hers_table.cso");
  size_t lost = 0;
  size_t last = 0;
  for (size_t index = 0; index < bare.size(); ++index) {
    if (std::max(std::abs(bare[index][0] - TrueTable()[index][0]), std::abs(bare[index][1] - TrueTable()[index][1])) <= 0.002) continue;
    ++lost;
    last = index / SHINE_SIDE;
  }
  std::printf("  her program as it is: off by %.5f from the processor at most, by over .002 in %zu texels, the roughest at roughness %.3f\n", off(bare, TrueTable()), lost, (last + 0.5) / SHINE_SIDE);
  // Untouched it still judges every row but the two smoothest.
  constexpr size_t NARROW = 2 * SHINE_SIDE;
  Bar(off({bare.begin() + NARROW, bare.end()}, {hers.begin() + NARROW, hers.end()}) <= 0.001, false, "N1 NVIDIA's own program untouched: from the third row on the same table");
  const auto run = [&](const std::string& name, const Changes* change) {
    const auto ours = fill((change != nullptr ? Compute(Compile("src/games/twattila/shine_table.cs_5_0.hlsl", "cs_5_0", *change)) : Compute(__shine_table.data(), __shine_table.size())).Get());
    const double from_truth = off(ours, TrueTable());
    const double from_hers = off(ours, hers);
    Bar(from_truth <= 0.002 && from_hers <= 0.001, change != nullptr,
        std::format("N1 the table{}: {} texels, a and b off by {:.5f} from 1,024 draws on the processor at most, by {:.5f} from NVIDIA's own program", name, ours.size(), from_truth, from_hers));
  };
  run("", nullptr);
  const Changes lamp = {{"const float k = 0.5f * alpha;", "const float k = 0.5f * place.y;"}};
  const Changes turned = {{"sum += float2(1.f - rise, rise) * weight;", "sum += float2(rise, 1.f - rise) * weight;"}};
  const Changes linear = {{"const float alpha = place.y * place.y;", "const float alpha = place.y;"}};
  run(", the masking by the roughness itself", &lamp);
  run(", a and b changed round", &turned);
  run(", the lobe as wide as the roughness", &linear);
}

// The method's own picture made light 1 everywhere, sure of it.
void WhitePicture() {
  D3D11_TEXTURE2D_DESC desc = {};
  const auto texture = TextureOf(nv::internal::runtime.chain_view.Get(), &desc);
  constexpr std::array<FLOAT, 4> ONE = {1.f, 1.f, 1.f, 1.f};
  for (UINT level = 0; level < desc.MipLevels; ++level) {
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = desc.Format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = level}};
    ComPtr<ID3D11UnorderedAccessView> uav;
    Must(device->CreateUnorderedAccessView(texture.Get(), &uav_desc, uav.GetAddressOf()), "the picture's view");
    context->ClearUnorderedAccessViewFloat(uav.Get(), ONE.data());
  }
}

constexpr Rgba SHINE_COLOUR = {1.f, 0.6f, 0.3f, 0.f};

// The sky's scene, its surfaces mirroring `reflectance` x SHINE_COLOUR (game_colour), the sky, the map and the sun 1, until it goes.
class ShineScene {
 public:
  explicit ShineScene(float reflectance, bool water = false) : scene(SkyScene(water)), game_cube_(cube) {
    auto materials = Read<Rgba>(scene.material.srv.Get());
    for (auto& material : materials) material = {SHINE_COLOUR[0], SHINE_COLOUR[1], SHINE_COLOUR[2], material[3]};
    scene.material = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, materials.data(), sizeof(Rgba));
    game_colour = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, Rgba{0.f, 0.f, 0.f, reflectance}).srv;
    game_occlusion = Filled(DXGI_FORMAT_R32_FLOAT, OCCLUSION).srv;
    cube = MakeCube(1, {std::vector<Rgba>(6, Rgba{1.f, 1.f, 1.f, 1.f})});
    sun = {1.f, 1.f, 1.f};
  }
  ~ShineScene() {
    cube = game_cube_;
    game_colour.Reset();
    game_occlusion.Reset();
    sun = {};
    nvidia_shine = false;
    Off();
  }
  ShineScene(const ShineScene&) = delete;
  ShineScene& operator=(const ShineScene&) = delete;

  static constexpr float OCCLUSION = 128.f / 255.f;
  Scene scene;

 private:
  ComPtr<ID3D11ShaderResourceView> game_cube_;
};

// N2 and N3, by the method now chosen: every pixel of land is the strength of its own F0, view and roughness, x its occlusion where the sky
// shows, without it where the method's picture does.
void TestShineStrength() {
  Off();
  for (const float reflectance : {0.01f, 0.04f, 0.6f}) {
    const ShineScene shining(reflectance);
    const Scene& scene = shining.scene;
    const auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
    const auto normals = Read<Rgba>(scene.normal.srv.Get());
    const Matrix view = View(scene.shot);
    nvidia_shine = true;
    for (const bool half_size : {false, true}) {
      const Pass pass = SkyPass(scene, half_size);
      const auto run = [&](const std::string& name, bool pictured, bool must_fail, const Plant* plant) {
        NewFrame();
        const bool drawn = DrawReflections(scene, pass, half_size);
        Unbind();
        std::optional<PlantedShaders> planted;
        if (plant != nullptr) {
          planted.emplace(*plant, half_size);
          DrawReflections(scene, pass, half_size);
          Unbind();
        }
        if (pictured) {
          WhitePicture();
        } else {
          NoPicture();
        }
        const auto picture = Blurred(scene, pass, half_size);
        std::array<size_t, SKY_BANDS> judged = {};
        std::array<double, SKY_BANDS> worst = {};
        for (UINT y = 0; y < H; ++y) {
          for (UINT x = 0; x < W; ++x) {
            const size_t index = size_t{y} * W + x;
            if (stencil[index][1] != 1u) continue;
            const std::array<double, 3> along = {((x + 0.5) / W * 2. - 1.) / SCALE_X, (1. - (y + 0.5) / H * 2.) / SCALE_Y, 1.};
            const double size = std::hypot(along[0], along[1], along[2]);
            double n_dot_v = 0.;
            for (int k = 0; k < 3; ++k) n_dot_v -= (along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2]) / size * (normals[index][k] * 2. - 1.);
            const int band = SkyBand(x);
            const double roughness = 1. - StoredGloss(BandGloss(band));
            if (!std::isfinite(n_dot_v)) {
              worst[band] = Worst(0., n_dot_v);
              continue;
            }
            ++judged[band];
            for (int k = 0; k < 3; ++k) {
              const double truth = TrueShine(reflectance * SHINE_COLOUR[k], reflectance * SHINE_COLOUR[1], std::clamp(n_dot_v, 0., 1.), roughness) * (pictured ? 1. : ShineScene::OCCLUSION);
              worst[band] = Worst(worst[band], std::abs(picture[index][k] / truth - 1.));
            }
          }
        }
        Bar(drawn && std::ranges::max(worst) <= 0.01 && std::ranges::min(judged) > 10000, must_fail,
            std::format("{} {} size, reflectance {:.2f}{}{}: 16 roughnesses, the strength off by {:.3f} % at most; {} pixels a roughness at least", pictured ? "N3 the picture," : "N2 the sky,", half_size ? "half" : "full", reflectance,
                        (method == nv::Method::AMD) ? ", AMD's" : "", name, 100. * std::ranges::max(worst), std::ranges::min(judged)));
      };
      run("", false, false, nullptr);
      if (method == nv::Method::AMD) continue;  // the same blurs; its picture ends at its roughness limit
      run("", true, false, nullptr);
      if (reflectance == 0.04f) {
        const std::string read = "float2(saturate(n_dot_v), roughness), 0.f));";
        const Plant turned = {.includes = ChangedInclude("ssr_nvidia.hlsli", read, "float2(saturate(n_dot_v), roughness), 0.f).yx);")};
        const Plant squared = {.includes = ChangedInclude("ssr_nvidia.hlsli", read, "float2(saturate(n_dot_v), roughness * roughness), 0.f));")};
        const Plant games = {.includes = ChangedInclude("rt_reflection.hlsli", "(rt_reflection_flags.y & 4u) != 0u &&", "false &&")};
        run(", a and b changed round", false, true, &turned);
        run(", the table read at roughness squared", false, true, &squared);
        run(", the game's factor", false, true, &games);
        const std::string sky_light = half_size ? "r3.xzw * r3.yyy" : "r0.xyz * r3.yyy";
        const std::string own_light = half_size ? "r3.xzw" : "r0.xyz";
        const std::string mix = "lerp(" + sky_light + ", chain.rgb, chain.a) * SsrNvidiaShine(";
        const Plant over_all = {.blur = {{mix, "r3.y * lerp(" + own_light + ", chain.rgb, chain.a) * SsrNvidiaShine("}}};
        run(", the occlusion on what the ray met too", true, true, &over_all);
        if (!half_size) {
          const Plant twice = {.pass = {{"if (nvidia_shine) o1.y = r0.z;", ""}}};
          run(", the game's factor left in the pass", false, true, &twice);
        }
      }
      if (reflectance == 0.6f) {
        const Plant once = {.includes = ChangedInclude("material_shine.hlsli", "return once * (1.f + average / (1.f - lost * average) * lost);", "return once;")};
        run(", the many bounces left out", false, true, &once);
      }
      if (reflectance == 0.01f) {
        const Plant bare = {.includes = ChangedInclude("material_shine.hlsli", "f0 * split.x + saturate(50.f * f0.g) * split.y", "f0 * split.x + split.y")};
        run(", b whole under an F0 of 0.02", false, true, &bare);
      }
    }
  }
}

// N4: Game's Look gives every bit of the shaders without the strength in them, under rays too; at NVIDIA water does.
void TestShineGamesLook() {
  Off();
  const ShineScene shining(0.04f, true);
  const Scene& scene = shining.scene;
  const Files without = ChangedInclude("rt_reflection.hlsli", "(rt_reflection_flags.y & 4u) != 0u &&", "false &&");
  for (const bool half_size : {false, true}) {
    const Pass pass = SkyPass(scene, half_size);
    const auto picture = [&](bool nvidia, bool old_shaders) {
      nvidia_shine = nvidia;
      NewFrame();
      nv::internal::runtime.frame = 7;  // the march's noise
      DrawReflections(scene, pass, half_size);
      Unbind();
      std::optional<PlantedShaders> planted;
      if (old_shaders) {
        planted.emplace(Plant{.includes = without}, half_size);
        DrawReflections(scene, pass, half_size);
        Unbind();
      }
      if (method == nv::Method::AMD) NoPicture();  // its history goes on from picture to picture
      return Blurred(scene, pass, half_size);
    };
    const auto old = picture(false, true);
    for (const bool nvidia : {false, true}) {
      const auto now = picture(nvidia, false);
      std::array<size_t, 2> different = {};  // water, land
      std::array<size_t, 2> lit = {};
      for (size_t index = 0; index < now.size(); ++index) {
        const size_t x = index % W;
        if (x + 64 > W / 2 && x < W / 2 + 64) continue;  // the taps' reach from one to the other
        const size_t land = (x < W / 2) ? 0 : 1;
        different[land] += (std::memcmp(&now[index], &old[index], sizeof(Rgba)) != 0) ? 1 : 0;
        lit[land] += (old[index][0] > 0.f) ? 1 : 0;
      }
      const std::string text = std::format("{} size{}: against the shaders without it {} of {} pixels of land and {} of {} of water have other bits", half_size ? "half" : "full", (method == nv::Method::AMD) ? ", AMD's" : "", different[1], lit[1],
                                           different[0], lit[0]);
      if (nvidia) {
        // What a ray from water met shines by the row too: the march's picture may differ there (N5), not much.
        Bar(different[1] > lit[1] / 2 && (method != nv::Method::AMD || different[0] == 0) && std::ranges::min(lit) > 100000, false, "N4 at NVIDIA, " + text);
      } else {
        Bar(different[0] == 0 && different[1] == 0 && std::ranges::min(lit) > 100000, false, "N4 Game's Look, " + text);
      }
    }
  }
  if (method == nv::Method::AMD) return;
  // Water by itself, no picture over it.
  for (const bool half_size : {false, true}) {
    const Pass pass = SkyPass(scene, half_size);
    std::array<std::vector<Rgba>, 2> pictures;
    for (const bool nvidia : {false, true}) {
      nvidia_shine = nvidia;
      NewFrame();
      DrawReflections(scene, pass, half_size);
      Unbind();
      NoPicture();
      pictures[nvidia ? 1 : 0] = Blurred(scene, pass, half_size);
    }
    size_t different = 0;
    size_t lit = 0;
    for (size_t index = 0; index < pictures[0].size(); ++index) {
      if (index % W >= W / 2 - 64) continue;
      different += (std::memcmp(&pictures[0][index], &pictures[1][index], sizeof(Rgba)) != 0) ? 1 : 0;
      lit += (pictures[0][index][0] > 0.f) ? 1 : 0;
    }
    Bar(different == 0 && lit > 100000, false, std::format("N4 water keeps the game's way, {} size: the row changes {} of {} pixels", half_size ? "half" : "full", different, lit));
  }
  // Land under rays, water marched: the row changes no bit.
  const Surface rays = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, Rgba{0.3f, 0.2f, 0.1f, 0.25f});
  before_draw = [&rays] { context->PSSetShaderResources(47, 1, rays.srv.GetAddressOf()); };
  for (const bool half_size : {false, true}) {
    const Pass pass = SkyPass(scene, half_size);
    const auto picture = [&](bool nvidia, bool planted) {
      nvidia_shine = nvidia;
      NewFrame();
      DrawReflections(scene, pass, half_size);
      Unbind();
      std::optional<PlantedShaders> fault;
      if (planted) {
        fault.emplace(Plant{.includes = ChangedInclude("rt_reflection.hlsli", "&& RtFilteredSky(material_flags, pass_flags);", "&& (material_flags & 4u) == 0u;")}, half_size);
        DrawReflections(scene, pass, half_size);
        Unbind();
      }
      NoPicture();
      return Blurred(scene, pass, half_size);
    };
    const auto game = picture(false, false);
    // At half size the blur leaves out what the rays light before it asks for the strength: the fault can't show there.
    for (const bool planted : (half_size ? std::vector<bool>{false} : std::vector<bool>{false, true})) {
      const auto nvidia = picture(true, planted);
      size_t different = 0;
      size_t lit = 0;
      for (size_t index = 0; index < game.size(); ++index) {
        different += (std::memcmp(&game[index], &nvidia[index], sizeof(Rgba)) != 0) ? 1 : 0;
        lit += (game[index][0] > 0.f) ? 1 : 0;
      }
      Bar(different == 0 && lit > 100000, planted,
          std::format("N4 rays on land, {} size{}: the row changes {} of {} pixels", half_size ? "half" : "full", planted ? ", the strength without asking for the rays" : "", different, lit));
    }
  }
  before_draw = nullptr;
}

// N6: the table is made once, at the first draw that asks; refused: the game's march, one log line, there by itself in the 60th frame; the flags' bit.
void TestShineHost() {
  Off();
  method = nv::Method::NVIDIA;
  nvidia_shine = false;
  nv::OnDestroyDevice(&mock_device);
  const Scene scene = SkyScene();
  const Pass pass = MakePass(scene, false);
  const auto frame = [&] {
    NewFrame();
    const bool drawn = DrawReflections(scene, pass, false);
    Unbind();
    return drawn;
  };
  const auto& table = nv::internal::runtime.objects.shine_table;
  const bool unasked = frame() && !table.view;
  nvidia_shine = true;
  const bool asked = frame() && table.view;
  const auto first = table.view;
  // Painted: a table made again would show.
  constexpr std::array<FLOAT, 4> MARK = {0.5f, 0.25f, 0.f, 0.f};
  if (asked) context->ClearUnorderedAccessViewFloat(table.level_uavs[0].Get(), MARK.data());
  const bool kept = asked && frame() && table.view == first && Half(Read<std::array<uint16_t, 2>>(table.view.Get())[0][0]) == 0.5f;
  Bar(unasked && asked && kept, false, std::format("N6 the table: none at Game's Look {}, there at the first draw at NVIDIA {}, not made again {}", unasked, asked, kept));
  Off();
  auto** functions = *reinterpret_cast<void***>(device.Get());
  constexpr size_t CREATE_TEXTURE_2D = 5;  // ID3D11DeviceVtbl
  DWORD protection = 0;
  Must(VirtualProtect(&functions[CREATE_TEXTURE_2D], sizeof(void*), PAGE_READWRITE, &protection) ? S_OK : E_FAIL, "the device's table");
  real_create_cube = reinterpret_cast<CreateCube>(std::exchange(functions[CREATE_TEXTURE_2D], reinterpret_cast<void*>(&RefusingSkies)));
  refuse_shine_table = true;
  const int lines = log_lines;
  const bool refused = !frame() && !frame();
  refuse_shine_table = false;
  bool waits = true;
  for (int turn = 0; turn < 58; ++turn) waits = !frame() && waits;
  const bool by_itself = frame() && table.view;
  functions[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(real_create_cube);
  VirtualProtect(&functions[CREATE_TEXTURE_2D], sizeof(void*), protection, &protection);
  Bar(refused && waits && by_itself && log_lines - lines == 1, false,
      std::format("N6 the table refused: the game's march {}, {} log line(s), waits on {}, there by itself in the 60th frame {}", refused, log_lines - lines, waits, by_itself));
  nvidia_shine = false;
  Off();
}

}  // namespace
