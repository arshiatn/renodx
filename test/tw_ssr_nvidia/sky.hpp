/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky filtered by roughness (src/games/twattila/sky_filter.hpp) on the card, for tw_ssr_nvidia and tw_ssr_amd: its levels against
// sky_reckon.hpp, and what the game's reflection pass and its blurs make of it, in closed form. S1 to S11: tests.cpp's first lines.
#pragma once

#include <DirectXPackedVector.h>

#include <memory>

#include "./pass.hpp"
#include "./sky_reckon.hpp"

namespace {

namespace sky = twattila::sky_filter;
using tw_sky::Rgba;
using Half4 = std::array<uint16_t, 4>;
using Changes = std::vector<std::pair<std::string, std::string>>;
using Files = std::map<std::string, std::string>;

std::vector<Half4> Halves(const std::vector<Rgba>& texels) {
  std::vector<Half4> halves(texels.size());
  for (size_t index = 0; index < texels.size(); ++index) {
    for (int k = 0; k < 4; ++k) halves[index][k] = DirectX::PackedVector::XMConvertFloatToHalf(texels[index][k]);
  }
  return halves;
}

// A cube as the game's (16 bits a colour) of its levels' texels, face behind face.
ComPtr<ID3D11ShaderResourceView> MakeCube(UINT side, const std::vector<std::vector<Rgba>>& levels) {
  std::vector<std::vector<Half4>> halves;
  for (const auto& level : levels) halves.push_back(Halves(level));
  std::vector<D3D11_SUBRESOURCE_DATA> data;
  for (UINT face = 0; face < 6; ++face) {
    for (UINT level = 0; level < levels.size(); ++level) {
      const size_t across = side >> level;
      data.push_back({.pSysMem = halves[level].data() + face * across * across, .SysMemPitch = static_cast<UINT>(across * sizeof(Half4))});
    }
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = static_cast<UINT>(levels.size()), .ArraySize = 6, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                     .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  ComPtr<ID3D11Texture2D> texture;
  Must(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()), "a sky");
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "a sky's view");
  return view;
}

ComPtr<ID3D11Texture2D> TextureOf(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  Must(resource.As(&texture), "a texture");
  texture->GetDesc(desc);
  return texture;
}

// The six faces of a level of a cube of 16 bits a colour.
std::vector<Rgba> ReadCube(ID3D11ShaderResourceView* view, UINT level) {
  D3D11_TEXTURE2D_DESC desc = {};
  const auto texture = TextureOf(view, &desc);
  const UINT levels = desc.MipLevels;
  const UINT side = desc.Width >> level;
  desc = {.Width = side, .Height = side, .MipLevels = 1, .ArraySize = 1, .Format = desc.Format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "a staging texture");
  std::vector<Rgba> texels;
  texels.reserve(size_t{side} * side * 6);
  for (UINT face = 0; face < 6; ++face) {
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), D3D11CalcSubresource(level, face, levels), nullptr);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read");
    for (UINT y = 0; y < side; ++y) {
      const auto* row = reinterpret_cast<const Half4*>(static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch);
      for (UINT x = 0; x < side; ++x) texels.push_back({Half(row[x][0]), Half(row[x][1]), Half(row[x][2]), Half(row[x][3])});
    }
    context->Unmap(staging.Get(), 0);
  }
  return texels;
}

using Filtered8 = std::array<std::vector<Rgba>, tw_sky::LEVELS>;

// The add-on's own filter of `of`, made anew.
Filtered8 FilterNow(ID3D11ShaderResourceView* of) {
  sky::sky_draws.fetch_add(1);
  auto* const view = Filtered(of);
  Must(view != nullptr ? S_OK : E_FAIL, "the filtered sky");
  Filtered8 levels;
  for (UINT level = 0; level < levels.size(); ++level) levels[level] = ReadCube(view, level);
  return levels;
}

std::array<double, 4> Wide(const Rgba& texel) { return {texel[0], texel[1], texel[2], texel[3]}; }

// The larger of the two; what is no number is off by more than any bar.
double Worst(double worst, double off) { return std::max(worst, std::isfinite(off) ? off : 1e9); }

// One of the filter's shaders with something planted, until the next Release (Off).
ComPtr<ID3D11ComputeShader> PlantedFilter(const char* file, const Changes& change) {
  return Compute(Compile(std::string("src/games/twattila/") + file, "cs_5_0", change));
}

// A saved sky (numpy's .npy of 6 x 256 x 256 x 3 halves, `<f2`); empty: no such file.
std::vector<Rgba> LoadSky(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return {};
  const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
  constexpr size_t TEXELS = size_t{tw_sky::SIDE} * tw_sky::SIDE * 6;
  constexpr size_t SIZE = TEXELS * 3 * sizeof(uint16_t);
  if (bytes.size() < SIZE || std::string(bytes.data(), 256).find("'<f2', 'fortran_order': False, 'shape': (6, 256, 256, 3)") == std::string::npos) {
    std::printf("FAIL setup: %s is no saved sky\n", path.c_str());
    std::exit(1);
  }
  std::vector<Rgba> texels(TEXELS);
  for (size_t index = 0; index < TEXELS; ++index) {
    std::array<uint16_t, 3> halves = {};
    std::memcpy(halves.data(), bytes.data() + bytes.size() - SIZE + index * sizeof(halves), sizeof(halves));
    texels[index] = {Half(halves[0]), Half(halves[1]), Half(halves[2]), 1.f};
  }
  return texels;
}

// As the card holds it.
tw_sky::Level Rounded(const std::vector<Rgba>& texels) {
  auto rounded = texels;
  for (auto& texel : rounded) {
    for (float& part : texel) part = Half(DirectX::PackedVector::XMConvertFloatToHalf(part));
  }
  return {tw_sky::SIDE, std::move(rounded)};
}

// S1 to S3. `folder`: the saved skies' (empty: ours alone).
void TestSkyFilter(const std::string& folder) {
  Off();
  std::vector<std::pair<std::string, tw_sky::Level>> skies = {{"our own sky", Rounded(tw_sky::OwnSky().Texels())}};
  if (!folder.empty()) {
    for (const char* name : {"day", "night", "sea", "siege"}) {
      const auto saved = LoadSky(folder + "/cube_" + name + ".npy");
      if (saved.empty()) {
        Bar(false, false, std::format("S1 no saved sky {} in {}", name, folder));
        continue;
      }
      skies.emplace_back(name, Rounded(saved));
    }
  }
  for (const auto& [name, of] : skies) {
    const auto held = tw_sky::Hold(of);
    const auto source = tw_sky::Plain(held, 5);
    const auto view = MakeCube(tw_sky::SIDE, {of.Texels()});
    const auto levels = FilterNow(view.Get());
    double brightest = 0.;
    for (const auto& texel : held.Texels()) brightest = std::max(brightest, tw_sky::Light(Wide(texel)));
    for (uint32_t level = 0; level < tw_sky::LEVELS; ++level) {
      const uint32_t side = tw_sky::SIDE >> level;
      double worst = 0.;
      for (size_t index = 0; index < levels[level].size(); ++index) {
        const auto truth = (level == 0) ? Wide(held.Texels()[index]) : tw_sky::Draws(source, tw_sky::TexelWay(side, index), level);
        const auto got = Wide(levels[level][index]);
        for (int k = 0; k < 3; ++k) worst = Worst(worst, std::abs(got[k] - truth[k]) / std::max(truth[k], 1e-3 * brightest));
        worst = Worst(worst, std::abs(got[3] - truth[3]));
      }
      Bar(worst <= 0.01, false, std::format("S1 {}, level {}: every texel within {:.3f} % of {} on the processor", name, level, 100. * worst, level == 0 ? "the held copy" : "the 64 draws"));
    }
    const auto truth = tw_sky::ExactMeans(held, 200);
    for (uint32_t level = 1; level < tw_sky::LEVELS; ++level) {
      const auto judged = tw_sky::JudgeLevel(truth, level, [&](size_t index) { return Wide(levels[level][index]); });
      Bar(judged.passes, false, std::format("S2 S3 {}, level {}: {}", name, level, judged.text));
    }
    if (&of != &skies.front().second) continue;
    const auto planted = [&](const char* fault, const char* file, const Changes& change, ComPtr<ID3D11ComputeShader>* shader, uint32_t first, uint32_t last) {
      const auto ours = std::exchange(*shader, PlantedFilter(file, change));
      const auto wrong = FilterNow(view.Get());
      *shader = ours;
      for (uint32_t level = first; level <= last; ++level) {
        const auto judged = tw_sky::JudgeLevel(truth, level, [&](size_t index) { return Wide(wrong[level][index]); });
        Bar(judged.passes, true, std::format("S2 S3 {}, level {}: {}", fault, level, judged.text));
      }
    };
    constexpr char FILTER[] = "sky_filter.cs_5_0.hlsl";
    constexpr char HOLD[] = "sky_filter_hold.cs_5_0.hlsl";
    const std::string lobe = "const float alpha = (level / SKY_LAST_LEVEL) * (level / SKY_LAST_LEVEL);";
    // std::addressof: a ComPtr's own & empties it.
    auto& shaders = sky::internal::state;
    planted("the limit on the mixed colour", FILTER, {{"4.f * around.rgb / max(1.f - around.a, 0.001f)", "4.f * around.rgb"}, {"most * (1.f - drawn.a)", "most"}}, std::addressof(shaders.filter), 5, 7);
    planted("the lobe of the level above", FILTER, {{lobe, "const float alpha = ((level + 1.f) / SKY_LAST_LEVEL) * ((level + 1.f) / SKY_LAST_LEVEL);"}}, std::addressof(shaders.filter), 2, 4);
    planted("the lobe of the level below", FILTER, {{lobe, "const float alpha = max(((level - 1.f) / SKY_LAST_LEVEL) * ((level - 1.f) / SKY_LAST_LEVEL), 1e-4f);"}}, std::addressof(shaders.filter), 2, 4);
    planted("the lower half not held", HOLD, {{"float3(direction.x, max(direction.y, 0.f), direction.z)", "direction"}}, std::addressof(shaders.hold), 4, 7);
    planted("a left at 0", HOLD, {{"sky * (1.f - ground), ground)", "sky * (1.f - ground), 0.f)"}}, std::addressof(shaders.hold), 1, 7);
  }
  Off();
}

// S10: the game's own further levels are never read, and of a larger cube every texel counts.
void TestSkyCopy() {
  Off();
  constexpr UINT LARGE = 1024;
  const auto black_below = [](const std::vector<Rgba>& first, UINT side) {
    std::vector<std::vector<Rgba>> levels = {first};
    while (side > 1) {
      side /= 2;
      levels.emplace_back(size_t{side} * side * 6, Rgba{});
    }
    return levels;
  };
  const auto right_below = [](const tw_sky::Level& first) {
    std::vector<std::vector<Rgba>> levels;
    for (const auto& level : tw_sky::Plain(first, static_cast<uint32_t>(std::bit_width(first.Side())) - 1)) levels.push_back(level.Texels());
    return levels;
  };
  const auto of_level_two = PlantedFilter("sky_filter_hold.cs_5_0.hlsl", {{"direction.z), 0.f).rgb", "direction.z), 2.f).rgb"}});
  const auto same = [](const Filtered8& a, const Filtered8& b) {
    size_t different = 0;
    for (size_t level = 0; level < a.size(); ++level) {
      for (size_t index = 0; index < a[level].size(); ++index) different += (a[level][index] != b[level][index]) ? 1 : 0;
    }
    return different;
  };
  for (const UINT side : {tw_sky::SIDE, LARGE}) {
    const auto of = tw_sky::OwnSky(side);
    const auto right = MakeCube(side, right_below(of));
    const auto black = MakeCube(side, black_below(of.Texels(), side));
    const size_t different = same(FilterNow(right.Get()), FilterNow(black.Get()));
    Bar(different == 0, false, std::format("S10 a cube of {} whose own levels are black: {} texels other than with right ones", side, different));
    const auto ours = std::exchange(sky::internal::state.hold, of_level_two);
    const size_t planted = same(FilterNow(right.Get()), FilterNow(black.Get()));
    sky::internal::state.hold = ours;
    Bar(planted == 0, true, std::format("S10 the copy made of the game's level 2 of {}: {} texels other", side, planted));
  }
  // One bright texel in each 4 x 4.
  std::vector<Rgba> dots(size_t{LARGE} * LARGE * 6);
  for (size_t index = 0; index < dots.size(); ++index) {
    if (index % 4 == 1 && index / LARGE % 4 == 2) dots[index] = {16.f, 16.f, 16.f, 1.f};
  }
  const auto view = MakeCube(LARGE, {dots});
  const auto held = FilterNow(view.Get())[0];
  double worst = 0.;
  size_t judged = 0;
  for (size_t index = 0; index < held.size(); ++index) {
    if (tw_sky::TexelWay(tw_sky::SIDE, index)[1] < 0.02) continue;  // the rows at the horizon, and what is held there
    worst = std::max(worst, std::abs(held[index][0] - 1.));
    ++judged;
  }
  Bar(worst <= 0.02 && judged > 150000, false, std::format("S10 one bright texel in each 4 x 4 of 1024: {} held texels within {:.3f} % of their mean", judged, 100. * worst));
  Off();
}

// The filtered sky's levels made plain colours: `colour(level)`.
void Paint(ID3D11ShaderResourceView* filtered, const std::function<Rgba(UINT)>& colour) {
  D3D11_TEXTURE2D_DESC desc = {};
  const auto texture = TextureOf(filtered, &desc);
  for (UINT level = 0; level < desc.MipLevels; ++level) {
    const UINT side = desc.Width >> level;
    const auto texels = Halves(std::vector<Rgba>(size_t{side} * side, colour(level)));
    for (UINT face = 0; face < 6; ++face) context->UpdateSubresource(texture.Get(), D3D11CalcSubresource(level, face, desc.MipLevels), nullptr, texels.data(), side * sizeof(Half4), 0);
  }
}

// The method's own picture taken out: the sky alone is left.
void NoPicture() {
  D3D11_TEXTURE2D_DESC desc = {};
  const auto texture = TextureOf(nv::internal::runtime.chain_view.Get(), &desc);
  constexpr std::array<FLOAT, 4> NONE = {};
  for (UINT level = 0; level < desc.MipLevels; ++level) {
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = desc.Format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = level}};
    ComPtr<ID3D11UnorderedAccessView> uav;
    Must(device->CreateUnorderedAccessView(texture.Get(), &uav_desc, uav.GetAddressOf()), "the picture's view");
    context->ClearUnorderedAccessViewFloat(uav.Get(), NONE.data());
  }
}

constexpr int SKY_BANDS = 16;
int SkyBand(UINT x) { return static_cast<int>(x * SKY_BANDS / W); }
float BandGloss(int band) { return static_cast<float>(ReadGloss(1. - band / 15.)); }

// A floor and a wall before the sky, in 16 roughnesses side by side; `water`: every surface left of the middle is water.
Scene SkyScene(bool water = false, std::array<UINT, 2> view = {W, H}, float far_plane = 0.f) {
  const auto format = std::exchange(normal_format, DXGI_FORMAT_R32G32B32A32_FLOAT);  // read below; tw_ssr_amd has another
  Scene scene = MakeScene({.name = "sky", .view = view, .kind = 2, .yaw = 50.f, .roughness = 0.4f, .far_plane = far_plane});
  normal_format = format;
  auto normals = Read<Rgba>(scene.normal.srv.Get());
  for (size_t index = 0; index < normals.size(); ++index) normals[index][3] = BandGloss(SkyBand(static_cast<UINT>(index % W)));
  scene.normal = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, normals.data(), sizeof(Rgba));
  std::vector<Rgba> materials(normals.size());
  for (size_t index = 0; index < materials.size(); ++index) materials[index] = {1.f, 1.f, 1.f, (water && index % W < W / 2) ? 4.f / 255.f : 0.f};
  scene.material = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, materials.data(), sizeof(Rgba));
  return scene;
}

// The pass's light in 32 bits.
Pass SkyPass(const Scene& scene, bool half_size) {
  Pass pass = MakePass(scene, half_size);
  const UINT by = half_size ? 2 : 1;
  pass.reflection = MakeSurface(W / by, H / by, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  return pass;
}

// The game's two blurs over the pass, by the add-on's hook.
std::vector<Rgba> Blurred(const Scene& scene, const Pass& pass, bool half_size) {
  const UINT by = half_size ? 2 : 1;
  struct {
    int32_t flags = 0;
    float min_normal_dot = 0.98f;
    float min_depth = 0.5f;
    float buffers_scale = 1.f;
  } const numbers = {.buffers_scale = 1.f / by};
  const auto constants = Constants(numbers);
  const std::array<ID3D11Buffer*, 2> buffers = {scene.camera.Get(), constants.Get()};
  const auto draw = [&](size_t blur, const std::array<ID3D11ShaderResourceView*, 6>& views, UINT first_linear, const Surface& target, std::array<UINT, 2> size) {
    context->ClearRenderTargetView(target.rtv.Get(), std::array<FLOAT, 4>{}.data());
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    BindTriangle(size);
    context->PSSetShaderResources(0, 6, views.data());
    for (UINT slot = 0; slot < 6; ++slot) context->PSSetSamplers(slot, 1, ((slot >= first_linear) ? linear_clamp : point_clamp).GetAddressOf());
    context->PSSetConstantBuffers(0, 2, buffers.data());
    context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
    BlurContext command = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[blur]};
    const auto result = nv::internal::OnBlurDraw(command);
    if (result.finalize_callback == nullptr) {
      Bar(false, false, "S the hook did not take a blur");
      return;
    }
    context->Draw(3, 0);
    result.finalize_callback(command, nullptr);
    Unbind();
  };
  const Surface first = MakeSurface(W / by, H / by, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  const Surface second = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  auto* const normal = scene.normal.srv.Get();
  auto* const material = scene.material.srv.Get();
  auto* const parameters = pass.parameters.srv.Get();
  draw(0, {normal, pass.reflection.srv.Get(), parameters}, 1, first, pass.view);
  if (half_size) {
    draw(2, {normal, (game_colour ? game_colour : white).Get(), material, scene.depth.srv.Get(), first.srv.Get(), parameters}, 4, second, scene.shot.view);
  } else {
    draw(1, {normal, material, first.srv.Get(), parameters}, 2, second, scene.shot.view);
  }
  return Read<Rgba>(second.srv.Get());
}

// A shader of the reflection pass or its blurs with something planted; `include`: in a file it includes.
struct Plant {
  Changes pass;
  Changes blur;    // the second
  Files includes;  // by the names both ask for them by
};
constexpr std::array<const char*, 2> PASS_FILES = {"src/games/twattila/shaders/ssr01_0x47D75349.ps_5_0.hlsl", "src/games/twattila/shaders/ssr00_0x66006BEA.ps_5_0.hlsl"};
constexpr std::array<const char*, 3> BLUR_FILES = {"src/games/twattila/shaders/reflections_blur_x_0xAEA114D4.ps_4_0.hlsl", "src/games/twattila/shaders/reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl",
                                                   "src/games/twattila/shaders/reflections_blur_y_half_0x81D33CEF.ps_4_0.hlsl"};

Files ChangedInclude(const std::string& name, const std::string& from, const std::string& to) {
  const auto bytes = ReadFile(repo_root + "/src/games/twattila/" + name);
  std::string text(bytes.begin(), bytes.end());
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
    std::printf("FAIL setup: '%s' not once in %s\n", from.c_str(), name.c_str());
    std::exit(1);
  }
  text.replace(at, from.size(), to);
  return {{"./" + name, text}, {"../" + name, text}};
}

// Puts `plant` in, until it goes. The add-on's blurs have to be made already.
class PlantedShaders {
 public:
  PlantedShaders(const Plant& plant, bool half_size) {
    const auto pixel = [&](const char* file, const char* profile, const Changes& change) {
      const auto code = Compile(file, profile, change, plant.includes);
      return Pixel(code->GetBufferPointer(), code->GetBufferSize());
    };
    auto& blurs = nv::internal::runtime.objects.game_blurs;
    ours_ = blurs;
    planted_pass = pixel(PASS_FILES[half_size ? 1 : 0], "ps_5_0", plant.pass);
    const size_t second = half_size ? 2 : 1;
    blurs[second] = pixel(BLUR_FILES[second], "ps_4_0", plant.blur);
    if (!plant.includes.empty()) blurs[0] = pixel(BLUR_FILES[0], "ps_4_0", {});
  }
  ~PlantedShaders() {
    nv::internal::runtime.objects.game_blurs = ours_;
    planted_pass.Reset();
  }
  PlantedShaders(const PlantedShaders&) = delete;
  PlantedShaders& operator=(const PlantedShaders&) = delete;

 private:
  std::array<ComPtr<ID3D11PixelShader>, 3> ours_;
};

// S4: which level a roughness reads, in the pass and (half size) in the second blur, the game's sampler wrapping and biased.
void TestSkyLevels() {
  Off();
  method = nv::Method::NVIDIA;
  const Scene scene = SkyScene();
  const auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
  const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                   .MipLODBias = -1.f, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  Must(device->CreateSamplerState(&desc, sky_sampler.ReleaseAndGetAddressOf()), "the game's sampler");
  for (const bool half_size : {false, true}) {
    const Pass pass = SkyPass(scene, half_size);
    const auto run = [&](const std::string& name, bool must_fail, const Plant* plant) {
      NewFrame();
      DrawReflections(scene, pass, half_size);
      Unbind();
      std::optional<PlantedShaders> planted;
      if (plant != nullptr) planted.emplace(*plant, half_size);
      Paint(nv::internal::runtime.sky_view.Get(), [](UINT level) { return Rgba{static_cast<float>(level), 0.f, 1.f, 0.f}; });
      context->ClearRenderTargetView(pass.reflection.rtv.Get(), std::array<FLOAT, 4>{}.data());
      DrawReflections(scene, pass, half_size);
      Unbind();
      NoPicture();
      const auto light = Read<Rgba>(pass.reflection.srv.Get());
      const auto blurred = Blurred(scene, pass, half_size);
      std::array<double, 2> worst = {};
      std::array<size_t, SKY_BANDS> judged = {};
      const UINT by = half_size ? 2 : 1;
      for (UINT y = 0; y < H / by; ++y) {
        for (UINT x = 0; x < W / by; ++x) {
          const auto& texel = light[size_t{y} * (W / by) + x];
          if (texel[2] <= 0.f) continue;
          const int band = SkyBand(half_size ? x * 2 + (y & 1u) : x);
          worst[0] = Worst(worst[0], std::abs(texel[0] / texel[2] - 7. * (1. - StoredGloss(BandGloss(band)))));
          ++judged[band];
        }
      }
      size_t shown = 0;
      for (size_t index = 0; index < blurred.size(); ++index) {
        if (stencil[index][1] != 1u || blurred[index][2] <= 0.f) continue;
        worst[1] = Worst(worst[1], std::abs(blurred[index][0] / blurred[index][2] - 7. * (1. - StoredGloss(BandGloss(SkyBand(static_cast<UINT>(index % W)))))));
        ++shown;
      }
      Bar(worst[0] <= 0.02 && worst[1] <= 0.02 && std::ranges::min(judged) > 10000 && shown > 1000000, must_fail,
          std::format("S4 {} size{}: 16 roughnesses read the level roughness x 7: the pass off by {:.4f}, behind the blurs by {:.4f}; {} texels a roughness at least, {} pixels", half_size ? "half" : "full", name, worst[0], worst[1],
                      std::ranges::min(judged), shown));
    };
    run("", false, nullptr);
    const Plant biased = {.pass = {{"FilteredSky(t_filtered_sky, s_ssr_chain,", "FilteredSky(t_filtered_sky, s_environment_s,"}}};
    const Plant decoded = {.pass = {{"SsrNvidiaRoughness(1.f - r0.y, r2.y / 255.f)", "r0.y"}}};
    const Plant eight = {.includes = ChangedInclude("sky_filter.hlsli", "SKY_LAST_LEVEL = 7.f", "SKY_LAST_LEVEL = 8.f")};
    run(", the game's biased sampler", true, &biased);
    run(", the gloss as the G-buffer holds it", true, &decoded);
    run(", roughness x 8", true, &eight);
    const Plant behind = {.blur = {{"SsrNvidiaRoughness(r1.w, material)", "1.f - r1.w"}}};
    if (half_size) run(", the gloss as the G-buffer holds it, in the second blur alone", true, &behind);
  }
  sky_sampler.Reset();
  Off();
}

// S7 and S9, by the method now chosen: a sky of 1, the map's light 1, every surface mirrors all of it: a pixel is its occlusion.
void TestSkyBrightness() {
  Off();
  const Scene scene = SkyScene();
  const auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
  const auto one = MakeCube(1, {std::vector<Rgba>(6, Rgba{1.f, 1.f, 1.f, 1.f})});
  const auto game_cube = std::exchange(cube, one);
  sun = {1.f, 1.f, 1.f};
  constexpr double OCCLUSION = 128. / 255.;
  const Surface grey = Filled(DXGI_FORMAT_R32_FLOAT, static_cast<float>(OCCLUSION));
  const Surface darker = Filled(DXGI_FORMAT_R32_FLOAT, 64.f / 255.f);  // the game's beside the rays': nobody may take it
  enum class Source { GAMES, OURS, RAYS };
  for (const bool half_size : {false, true}) {
    const Pass pass = SkyPass(scene, half_size);
    for (const auto& [source, source_name] : {std::pair{Source::GAMES, "the game's occlusion"}, {Source::OURS, "ours in its place"}, {Source::RAYS, "the rays' occlusion"}}) {
      const bool traced = source == Source::RAYS;
      if (traced) before_draw = [&grey] { context->PSSetShaderResources(46, 1, grey.srv.GetAddressOf()); };
      if (source == Source::OURS) {
        game_occlusion.Reset();
        rays_occlusion = grey.srv;
      } else {
        game_occlusion = (traced ? darker : grey).srv;
        rays_occlusion.Reset();
      }
      const auto run = [&](const std::string& name, bool must_fail, const Plant* plant) {
        NewFrame();
        const bool drawn = DrawReflections(scene, pass, half_size);
        Unbind();
        std::optional<PlantedShaders> planted;
        if (plant != nullptr) {
          planted.emplace(*plant, half_size);
          DrawReflections(scene, pass, half_size);
          Unbind();
        }
        NoPicture();
        const auto picture = Blurred(scene, pass, half_size);
        std::array<size_t, 2> judged = {};  // inside, at an outline
        std::array<double, 2> worst = {};
        size_t left_out = 0;
        for (UINT y = 1; y + 1 < H; ++y) {
          for (UINT x = 1; x + 1 < W; ++x) {
            const size_t index = size_t{y} * W + x;
            if (stencil[index][1] != 1u) {
              left_out += (picture[index][0] != 0.f || picture[index][1] != 0.f || picture[index][2] != 0.f) ? 1 : 0;
              continue;
            }
            size_t edge = 0;
            for (const size_t beside : {index - W - 1, index - W, index - W + 1, index - 1, index + 1, index + W - 1, index + W, index + W + 1}) edge = (stencil[beside][1] != 1u) ? 1 : edge;
            ++judged[edge];
            for (int k = 0; k < 3; ++k) worst[edge] = Worst(worst[edge], std::abs(picture[index][k] / OCCLUSION - 1.));
          }
        }
        Bar(drawn && worst[0] <= 0.005 && worst[1] <= 0.01 && judged[0] > 1000000 && judged[1] > 1000 && left_out == 0, must_fail,
            std::format("S9 S7 {} size, {}{}{}: {} pixels off by {:.3f} % at most, {} at outlines by {:.3f} %; {} lit where the pass draws nothing", half_size ? "half" : "full", source_name,
                        (method == nv::Method::AMD) ? ", AMD's" : "", name, judged[0], 100. * worst[0], judged[1], 100. * worst[1], left_out));
      };
      run("", false, nullptr);
      if (method == nv::Method::AMD) continue;
      if (traced) {
        const Plant none = half_size ? Plant{.blur = {{"occlusion).xwyz", "1.f).xwyz"}}} : Plant{.pass = {{"if (rt_surface) r1.xyz *= occlusion;", ""}}};
        const Plant twice = half_size ? Plant{.blur = {{"occlusion).xwyz", "occlusion * occlusion).xwyz"}}}
                                      : Plant{.pass = {{"if (rt_surface) r1.xyz *= occlusion;", "if (rt_surface) r1.xyz *= occlusion * occlusion;"}}};
        run(", the occlusion left out", true, &none);
        run(", the occlusion taken twice", true, &twice);
        const Plant unasked = {.blur = {{"(occlusion_width != 0u)", "(false)"}}};
        if (half_size) run(", the rays' not asked", true, &unasked);
      } else if (half_size && source == Source::OURS) {
        held_too_early = true;
        run(", the view held before ours is there", true, nullptr);
        held_too_early = false;
      } else if (half_size) {
        const Plant undrawn = {.blur = {{"occlusion).xwyz", "s_blur_parameters_buffer.SampleLevel(s_blur_parameters_buffer_s, g_screen_size.zw * v0.xy, 0).y).xwyz"}}};
        const Plant passes = {.blur = {{"const bool filtered_sky = rt_blur == RT_BLUR_CENTRE &&", "const bool filtered_sky = false &&"}}};
        run(", undrawn texels in the factor", true, &undrawn);
        run(", the blur without its own read", true, &passes);
      }
    }
    before_draw = nullptr;
    game_occlusion.Reset();
  }
  if (method == nv::Method::NVIDIA) {
    // S9 at half size, water left of the middle: the game's occlusion grey and white.
    const Scene shore = SkyScene(true);
    const Pass pass = SkyPass(shore, true);
    const auto run = [&](const std::string& name, const Plant* plant) {
      NewFrame();
      DrawReflections(shore, pass, true);
      Unbind();
      std::optional<PlantedShaders> planted;
      if (plant != nullptr) planted.emplace(*plant, true);
      std::array<std::vector<Rgba>, 2> pictures;
      for (size_t index = 0; index < pictures.size(); ++index) {
        game_occlusion = (index == 0) ? grey.srv : white;
        DrawReflections(shore, pass, true);
        Unbind();
        NoPicture();
        pictures[index] = Blurred(shore, pass, true);
      }
      std::array<size_t, 2> different = {};  // water, land
      for (size_t index = 0; index < pictures[0].size(); ++index) {
        if (stencil[index][1] != 1u) continue;
        different[(index % W < W / 2) ? 0 : 1] += (std::memcmp(&pictures[0][index], &pictures[1][index], sizeof(Rgba)) != 0) ? 1 : 0;
      }
      Bar(different[0] == 0 && different[1] > 1000000, plant != nullptr,
          std::format("S9 half size, water beside land{}: another occlusion changes {} pixels of water, {} of land", name, different[0], different[1]));
    };
    run("", nullptr);
    const Plant of_land = {.pass = {{"if (filtered_sky) o1.y = 1.f;", ""}}};
    run(", the land's occlusion left in the pass's factor", &of_land);
    game_occlusion.Reset();
  }
  cube = game_cube;
  sun = {};
  Off();
}

// S13: a sky without light, so that a surface shows the map alone. Unpainted (plain white) it is the deep sea; painted, also with the game's brightest
// snow and with white but for one step of BC3's red, it is the map's own colour squared; the game's own reflections keep their white floor.
void TestUnpaintedMap() {
  Off();
  method = nv::Method::NVIDIA;
  const Scene scene = SkyScene();
  const auto game_cube = std::exchange(cube, MakeCube(1, {std::vector<Rgba>(6, Rgba{0.f, 0.f, 0.f, 1.f})}));
  sun = {1.f, 1.f, 1.f};
  const auto old_sea = std::exchange(deep_sea, {0.02f, 0.05f, 0.09f});
  constexpr float GREY = 0.5f;
  const auto map_of = [](const Rgba& colour) { return Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, colour); };
  const Surface grey = map_of({GREY, GREY, GREY, 1.f});
  struct Ground {
    const char* name;
    Rgba colour;
    bool painted;
  };
  constexpr std::array<Ground, 3> GROUNDS = {{{"no land", {1.f, 1.f, 1.f, 1.f}, false}, {"the brightest snow", {0.968f, 0.984f, 0.968f, 1.f}, true}, {"white but for a step of red", {0.989f, 1.f, 1.f, 1.f}, true}}};
  for (const bool half_size : {false, true}) {
    const Pass pass = SkyPass(scene, half_size);
    // The pass's own target, then the picture behind the blurs.
    const auto pictures = [&](const Surface& map, bool ours, const Plant* plant) {
      before_draw = [&map] { context->PSSetShaderResources(5, 1, map.srv.GetAddressOf()); };
      std::array<std::vector<Rgba>, 2> read;
      if (ours) {
        NewFrame();
      } else {
        Off();
      }
      DrawReflections(scene, pass, half_size);
      Unbind();
      std::optional<PlantedShaders> planted;
      if (plant != nullptr) {
        planted.emplace(*plant, half_size);
        DrawReflections(scene, pass, half_size);
        Unbind();
      }
      read[0] = Read<Rgba>(pass.reflection.srv.Get());
      if (ours) {
        NoPicture();
        read[1] = Blurred(scene, pass, half_size);
      }
      before_draw = nullptr;
      return read;
    };
    const auto known = pictures(grey, true, nullptr)[1];
    const Plant all_land = {.includes = ChangedInclude("sky_filter.hlsli", "return any(map < 0.995f);", "return true;")};
    const Plant low_bar = {.includes = ChangedInclude("sky_filter.hlsli", "return any(map < 0.995f);", "return any(map < 0.96f);")};
    for (const Ground& ground : GROUNDS) {
      const Surface map = map_of(ground.colour);
      for (const Plant* const plant : {static_cast<const Plant*>(nullptr), ground.painted ? &low_bar : &all_land}) {
        const auto picture = pictures(map, true, plant)[1];
        size_t judged = 0;
        double worst = 0.;
        for (size_t index = 0; index < picture.size(); ++index) {
          if (known[index][0] <= 1e-3f) continue;
          ++judged;
          for (int k = 0; k < 3; ++k) {
            const double light = ground.painted ? (static_cast<double>(ground.colour[k]) * ground.colour[k]) : deep_sea[k];
            worst = Worst(worst, std::abs(picture[index][k] / static_cast<double>(known[index][k]) * (GREY * GREY) / light - 1.));
          }
        }
        Bar(worst <= 0.005 && judged > 100000, plant != nullptr,
            std::format("S13 {} size, {}{}: {} pixels over the map off by {:.3f} % at most", half_size ? "half" : "full", ground.name,
                        (plant == nullptr) ? "" : (ground.painted ? ", a lower bar" : ", all of it taken for land"), judged, 100. * worst));
      }
    }
    // The game's own: the bits of the pass before the deep sea came in (its text then), a white floor under the horizon.
    const Surface white_map = map_of(GROUNDS[0].colour);
    const auto now = pictures(white_map, false, nullptr)[0];
    // Lit by the floor alone, at most 1: what the game's march meets is a pixel's own number + 1. Planted: the sea in the game's own mix too.
    const size_t lit = static_cast<size_t>(std::ranges::count_if(now, [](const Rgba& texel) { return texel[0] > 1e-3f && texel[0] <= 1.f; }));
    for (const bool sea : {false, true}) {
      std::vector<std::pair<std::string, std::string>> change = {{"const bool land = MapShowsLand(r6.xyz);", ""},
                                                                 {"land ? r6.xyz : (g_deep_water_colour.xyz * sun_colour.xyz * saturate(-sun_direction.y))", "r6.xyz"}};
      if (sea) change = {{"r6.xyz = r6.xyz * r1.www + -r1.xyz;", "r6.xyz = sunlit_map * r1.www + -r1.xyz;"}};
      const auto code = Compile(PASS_FILES[half_size ? 1 : 0], "ps_5_0", change);
      planted_pass = Pixel(code->GetBufferPointer(), code->GetBufferSize());
      const auto other = pictures(white_map, false, nullptr)[0];
      planted_pass.Reset();
      Bar(std::memcmp(now.data(), other.data(), now.size() * sizeof(Rgba)) == 0 && lit > 25000, sea,
          std::format("S13 {} size, the game's own reflections{}: the same bits, {} texels over the white floor lit", half_size ? "half" : "full",
                      sea ? ", the sea in their mix too" : "", lit));
    }
  }
  deep_sea = old_sea;
  cube = game_cube;
  sun = {};
  Off();
}

// S12: what the half-size blur works out anew, against the full-size pass and its blurs: the place on the sunlit map and the map's level (a sky
// that is all map; the map a ramp in u and v, its third colour the level's number), and the occlusion (a wave of 16 pixels) at the pixel itself.
void TestSkyPlace() {
  Off();
  method = nv::Method::NVIDIA;
  const Scene scene = SkyScene();
  const auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
  const auto normals = Read<Rgba>(scene.normal.srv.Get());
  constexpr UINT SIDE = 1024;
  constexpr UINT LEVELS = 11;
  std::vector<std::vector<Rgba>> levels;
  std::vector<D3D11_SUBRESOURCE_DATA> data;
  for (UINT level = 0; level < LEVELS; ++level) {
    const UINT side = SIDE >> level;
    std::vector<Rgba> texels(size_t{side} * side);
    for (size_t index = 0; index < texels.size(); ++index) {
      texels[index] = {0.3f + 0.7f * (static_cast<float>(index % side) + 0.5f) / static_cast<float>(side), 0.3f + 0.7f * (static_cast<float>(index / side) + 0.5f) / static_cast<float>(side),
                       (4.f + static_cast<float>(level)) / 14.f, 1.f};
    }
    levels.push_back(std::move(texels));
    data.push_back({.pSysMem = levels.back().data(), .SysMemPitch = static_cast<UINT>(side * sizeof(Rgba))});
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = LEVELS, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> map;
  Must(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()), "the map");
  Must(device->CreateShaderResourceView(texture.Get(), nullptr, map.GetAddressOf()), "the map's view");
  const auto wave = [](UINT at) { return std::abs(std::fmod(static_cast<float>(at) + 0.5f, 16.f) - 8.f) / 8.f; };
  std::vector<float> occlusion(size_t{W} * H);
  for (size_t index = 0; index < occlusion.size(); ++index) occlusion[index] = 0.6f + 0.2f * wave(static_cast<UINT>(index % W)) + 0.2f * wave(static_cast<UINT>(index / W));
  game_occlusion = MakeSurface(W, H, DXGI_FORMAT_R32_FLOAT, 0, occlusion.data(), sizeof(float)).srv;
  before_draw = [&map] { context->PSSetShaderResources(5, 1, map.GetAddressOf()); };
  sun = {1.f, 1.f, 1.f};
  const auto picture = [&](bool half_size, const Plant* plant) {
    const UINT by = half_size ? 2 : 1;
    Pass pass = SkyPass(scene, half_size);
    pass.parameters = MakeSurface(W / by, H / by, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_RENDER_TARGET);
    // MakePass's, the map 64 units wide.
    pass.constants = Constants(std::array<float, 24>{0.f, 1.f, 20.f, 0.f, 0.4f, 1.f, 0.9f, 1.f, 0.1f, 0.996f, 0.99f, 0.f, 2.f, 5.f, 0.06f, 0.f, 0.5f, 0.5f, 64.f, -64.f, 1.f / static_cast<float>(by), 0.f, 0.f, 0.f});
    NewFrame();
    DrawReflections(scene, pass, half_size);
    Unbind();
    std::optional<PlantedShaders> planted;
    if (plant != nullptr) planted.emplace(*plant, half_size);
    Paint(nv::internal::runtime.sky_view.Get(), [](UINT) { return Rgba{0.f, 0.f, 0.f, 1.f}; });
    DrawReflections(scene, pass, half_size);
    Unbind();
    NoPicture();
    return Blurred(scene, pass, half_size);
  };
  const auto truth = picture(false, nullptr);
  const auto run = [&](const std::string& name, const Plant* plant) {
    const auto got = picture(true, plant);
    std::array<double, 3> worst = {};
    size_t judged = 0;
    size_t over = 0;
    for (UINT y = 2; y + 2 < H; ++y) {
      for (UINT x = 2; x + 2 < W; ++x) {
        // At an outline and where floor and wall meet, a quad's steps are nobody's.
        const size_t index = size_t{y} * W + x;
        bool inside = stencil[index][1] == 1u;
        for (const size_t beside : {index - 2 * W - 2, index - 2 * W, index - 2 * W + 2, index - 2, index + 2, index + 2 * W - 2, index + 2 * W, index + 2 * W + 2}) {
          inside = inside && stencil[beside][1] == 1u && std::memcmp(&normals[beside], &normals[index], 3 * sizeof(float)) == 0;
        }
        if (!inside) continue;
        ++judged;
        double off = 0.;
        for (int k = 0; k < 3; ++k) {
          const double channel_off = std::abs(got[index][k] / truth[index][k] - 1.);
          worst[k] = Worst(worst[k], channel_off);
          off = Worst(off, channel_off);
        }
        over += (off > 0.01) ? 1 : 0;
      }
    }
    Bar(std::ranges::max(worst) <= 0.01 && judged > 1000000, plant != nullptr,
        std::format("S12 half size against full{}: {} pixels off by {:.3f} % (the map's u), {:.3f} % (v), {:.3f} % (its level) at most, {} by over 1 %", name, judged, 100. * worst[0], 100. * worst[1], 100. * worst[2], over));
  };
  run("", nullptr);
  const Plant depth = {.blur = {{"gbuffer_channel_4_sampler.Load(int3(v0.xy, 0)).x", "gbuffer_channel_4_sampler.Load(int3(uint2(v0.xy) / 2u * 2u, 0)).x"}}};
  const Plant middle = {.blur = {{"v0.xy * g_viewport_dimensions.zw, 0.f)", "(floor(v0.xy * 0.5f) * 2.f + 1.f) * g_viewport_dimensions.zw, 0.f)"}}};
  const Plant sharpest = {.blur = {{"t_terrain.SampleGrad(s_linear_clamp, map_place, map_across, map_down)", "t_terrain.SampleLevel(s_linear_clamp, map_place, 0.f)"}}};
  run(", the depth of its 2 x 2's first pixel", &depth);
  run(", the occlusion at the middle of its 2 x 2", &middle);
  run(", the map at its sharpest", &sharpest);
  before_draw = nullptr;
  game_occlusion.Reset();
  sun = {};
  Off();
}

// S12, a second surface: single pixels lie half as far away, and so do blocks of 5 x 5, each with an occlusion of its own; a sky and a map of 1 as in
// S9, so a pixel is its occlusion and every drawn pixel is judged, at outlines and in the view's last column and row too. Blocks of 5 x 3 are skin: at
// their surface's own depth, but not drawn (stencil 3). The occlusion holds the whole view, as the game's; `half_occlusion`: at half its size, as the game's own
// is, the truth then the full-size pass and its blurs over the same.
void TestSkySecondSurface(std::array<UINT, 2> view, float far_plane, bool half_occlusion, const std::vector<std::pair<std::string, Plant>>& plants) {
  Off();
  method = nv::Method::NVIDIA;
  Scene scene = SkyScene(false, view, far_plane);
  auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
  auto depths = Read<float>(scene.depth.srv.Get());
  const float at_infinity = DepthAtInfinity(scene.shot);
  const UINT by = half_occlusion ? 2 : 1;
  const std::array<UINT, 2> size = {view[0] / by, view[1] / by};
  std::vector<float> occlusion(size_t{size[0]} * size[1]);
  for (UINT y = 0; y < view[1]; ++y) {
    for (UINT x = 0; x < view[0]; ++x) {
      const size_t index = size_t{y} * W + x;
      if (stencil[index][1] == 1u && x / 5 % 5 == 2 && y / 3 % 7 == 3) stencil[index][1] = 3;
      const bool nearer = stencil[index][1] == 1u && (((x + 7 * y) % 29 == 0) || (x / 5 % 6 == 0 && y / 5 % 6 == 0));
      if (nearer) depths[index] = at_infinity - 2.f * (at_infinity - depths[index]);
      if (x % by == 0 && y % by == 0) occlusion[size_t{y / by} * size[0] + x / by] = (nearer ? 0.2f : 0.7f) + 0.02f * static_cast<float>((x * 7 + y * 5) % 11);
    }
  }
  scene.depth = MakeSurface(W, H, DXGI_FORMAT_R32_FLOAT, 0, depths.data(), sizeof(float));
  scene.stencil = MakeSurface(W, H, DXGI_FORMAT_R8G8_UINT, 0, stencil.data(), sizeof(stencil[0]));
  game_occlusion = MakeSurface(size[0], size[1], DXGI_FORMAT_R32_FLOAT, 0, occlusion.data(), sizeof(float)).srv;
  const auto game_cube = std::exchange(cube, MakeCube(1, {std::vector<Rgba>(6, Rgba{1.f, 1.f, 1.f, 1.f})}));
  sun = {1.f, 1.f, 1.f};
  const auto picture = [&](bool half_size, const Plant* plant) {
    Pass pass = SkyPass(scene, half_size);
    if (!half_size) pass.parameters = MakeSurface(W, H, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_RENDER_TARGET);
    context->ClearRenderTargetView(pass.parameters.rtv.Get(), std::array<FLOAT, 4>{}.data());
    NewFrame();
    DrawReflections(scene, pass, half_size);
    Unbind();
    std::optional<PlantedShaders> planted;
    if (plant != nullptr) planted.emplace(*plant, half_size);
    NoPicture();
    return Blurred(scene, pass, half_size);
  };
  const auto full_size = half_occlusion ? picture(false, nullptr) : std::vector<Rgba>{};
  const auto run = [&](const std::string& name, const Plant* plant) {
    const auto got = picture(true, plant);
    double worst = 0.;
    size_t judged = 0;
    size_t over = 0;
    for (UINT y = 0; y < view[1]; ++y) {
      for (UINT x = 0; x < view[0]; ++x) {
        const size_t index = size_t{y} * W + x;
        if (stencil[index][1] != 1u) continue;
        ++judged;
        const double off = std::abs(got[index][0] / (half_occlusion ? full_size[index][0] : occlusion[size_t{y} * size[0] + x]) - 1.);
        worst = Worst(worst, off);
        over += (off <= 0.01) ? 0 : 1;
      }
    }
    // A scene without enough to judge fails with a fault in it too.
    const bool enough = judged > 1000000;
    Bar((plant == nullptr) ? (enough && over == 0) : (!enough || over == 0), plant != nullptr,
        std::format("S12 a second surface before the first at {} x {}{}{}{}: {} pixels off by {:.3f} % at most, {} by over 1 %", view[0], view[1], (far_plane > 0.f) ? std::format(", the far plane at {:.0f}", far_plane) : "",
                    half_occlusion ? ", an occlusion of half size" : "", name, judged, 100. * worst, over));
  };
  run("", nullptr);
  for (const auto& [name, plant] : plants) run(", " + name, &plant);
  cube = game_cube;
  game_occlusion.Reset();
  sun = {};
  Off();
}

void TestSkySecondSurface() {
  // The blur's own words, planted on.
  const std::string place = "v0.xy * g_viewport_dimensions.zw, 0.f)";
  const std::pair<std::string, Plant> first = {"the first pixel of its 2 x 2", {.blur = {{place, "(floor(v0.xy * 0.5f) * 2.f + 0.5f) * g_viewport_dimensions.zw, 0.f)"}}}};
  TestSkySecondSurface({W, H}, 0.f, false, {first});
  TestSkySecondSurface({W, H}, 5000.f, false, {});
  for (const std::array<UINT, 2> view : {std::array<UINT, 2>{2560, 1440}, {2573, 1447}}) {
    TestSkySecondSurface(view, 0.f, false, {first, {"without the render share", {.blur = {{place, "v0.xy * g_screen_size.zw, 0.f)"}}}}});
  }
  TestSkySecondSurface({W, H}, 0.f, true, {{"no sampler", {.blur = {{"t_ssr_ambient.SampleLevel(s_ssr_chain, " + place, "t_ssr_ambient.Load(int3(v0.xy * 0.5f, 0))"}}}}});
}

// S11: rays on land, water marched: no pixel knows the filtered sky.
void TestSkyUnderRays() {
  Off();
  method = nv::Method::NVIDIA;
  const Scene scene = SkyScene(true);
  const Surface rays = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, Rgba{0.3f, 0.2f, 0.1f, 0.25f});
  before_draw = [&rays] { context->PSSetShaderResources(47, 1, rays.srv.GetAddressOf()); };
  for (const bool half_size : {false, true}) {
    const Pass pass = SkyPass(scene, half_size);
    const auto run = [&](bool planted) {
      NewFrame();
      DrawReflections(scene, pass, half_size);
      Unbind();
      std::optional<PlantedShaders> fault;
      if (planted) fault.emplace(Plant{.includes = ChangedInclude("rt_reflection.hlsli", " && (!RtReflectionsBound() || RtWholeBarred(pass_flags));", ";")}, half_size);
      std::array<std::vector<Rgba>, 2> pictures;
      for (const float brightness : {1.f, 5.f}) {
        Paint(nv::internal::runtime.sky_view.Get(), [brightness](UINT) { return Rgba{brightness, brightness, brightness, 0.f}; });
        DrawReflections(scene, pass, half_size);
        Unbind();
        pictures[brightness == 1.f ? 0 : 1] = Blurred(scene, pass, half_size);
      }
      std::array<size_t, 2> different = {};  // water, land
      std::array<size_t, 2> lit = {};
      for (size_t index = 0; index < pictures[0].size(); ++index) {
        const size_t land = (index % W < W / 2) ? 0 : 1;
        different[land] += (std::memcmp(&pictures[0][index], &pictures[1][index], sizeof(Rgba)) != 0) ? 1 : 0;
        lit[land] += (pictures[0][index][0] > 0.f) ? 1 : 0;
      }
      Bar(different[0] == 0 && different[1] == 0 && std::ranges::min(lit) > 100000, planted,
          std::format("S11 {} size, rays on land and water marched{}: another filtered sky changes {} of {} pixels of land, {} of {} of water", half_size ? "half" : "full", planted ? ", the condition without the rays" : "",
                      different[1], lit[1], different[0], lit[0]));
    };
    run(false);
    run(true);
  }
  before_draw = nullptr;
  Off();
}

// ID3D11Device::CreateTexture2D, failing for a cube while `refuse_skies`, for the strength's table (shine.hpp) while `refuse_shine_table`.
using CreateCube = HRESULT(__stdcall*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
CreateCube real_create_cube = nullptr;
bool refuse_skies = false;
bool refuse_shine_table = false;
HRESULT __stdcall RefusingSkies(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if (refuse_skies && (desc->MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) != 0u) return E_OUTOFMEMORY;
  if (refuse_shine_table && desc->Width == 64 && desc->Format == DXGI_FORMAT_R16G16_FLOAT) return E_OUTOFMEMORY;
  return real_create_cube(self, desc, data, texture);
}

// S8, and S3 at the roughest levels, of the host: also run with its planted faults.
void TestSkyHost() {
  Off();
  method = nv::Method::NVIDIA;
  const auto game_cube = cube;
  {
    const auto of = Rounded(tw_sky::OwnSky().Texels());
    const auto truth = tw_sky::ExactMeans(tw_sky::Hold(of), 200);
    const auto levels = FilterNow(MakeCube(tw_sky::SIDE, {of.Texels()}).Get());
    for (const uint32_t level : {6u, 7u}) {
      const auto judged = tw_sky::JudgeLevel(truth, level, [&](size_t index) { return Wide(levels[level][index]); });
      Bar(judged.passes, false, std::format("S3 the host's own levels, {}: {}", level, judged.text));
    }
  }
  const Scene scene = SkyScene();
  const Pass pass = MakePass(scene, false);
  const auto frame = [&] {
    NewFrame();
    const bool drawn = DrawReflections(scene, pass, false);
    Unbind();
    return drawn;
  };
  // Whether the last frame made the filtered sky anew: what is painted into it is gone. Paints it again.
  const auto made_anew = [&] {
    auto* const view = sky::internal::state.filtered.view.Get();
    const bool anew = ReadCube(view, 7)[0][0] != 99.f;
    Paint(view, [](UINT) { return Rgba{99.f, 99.f, 99.f, 0.f}; });
    return anew;
  };
  const bool first = frame() && made_anew();
  const bool none = frame() && !made_anew();
  Bar(first && none, false, std::format("S8 made at the first draw {}, not again without a change {}", first, none));
  sky::sky_draws.fetch_add(1);
  const bool drawn_again = frame() && made_anew();
  Bar(drawn_again && frame() && !made_anew(), false, std::format("S8 a sky drawn again: made anew once {}", drawn_again));
  const auto another = MakeCube(1, {std::vector<Rgba>(6, Rgba{0.4f, 0.6f, 0.9f, 1.f})});
  cube = another;
  const bool new_cube = frame() && made_anew();
  Bar(new_cube && frame() && !made_anew(), false, std::format("S8 a new cube of the same size: made anew once {}", new_cube));
  const auto mips = [](ID3D11ShaderResourceView* view) { return sky::internal::OnGenerateMips(&commands, {reinterpret_cast<uint64_t>(view)}); };
  const bool skipped = mips(game_cube.Get());
  const bool other_kept = frame() && !made_anew();
  const bool skipped_too = mips(another.Get());
  const bool unknown = frame() && made_anew();
  Bar(!skipped && !skipped_too && other_kept && unknown, false, std::format("S8 GenerateMips on the cube makes it anew {}, on another texture not {}, the game's call goes on {}", unknown, other_kept, !skipped && !skipped_too));

  // A cube that no draw reaches, filled behind its first reflection (the campaign map's may be): each way through the events that Install asked for.
  {
    sky::Install();
    constexpr UINT SIDE = 4;
    const auto filled = [](float light) { return MakeCube(SIDE, {std::vector<Rgba>(size_t{SIDE} * SIDE * 6, Rgba{light, light, light, 1.f})}); };
    const auto texture_of = [](ID3D11View* view) {
      D3D11_TEXTURE2D_DESC desc = {};
      return TextureOf(view, &desc);
    };
    const auto late = filled(0.f);
    const auto elsewhere = filled(0.f);
    const auto to = texture_of(late.Get());
    const auto handle = [](const ComPtr<ID3D11Texture2D>& texture) { return reshade::api::resource{reinterpret_cast<uint64_t>(texture.Get())}; };
    cube = late;
    const bool black_first = frame() && made_anew();
    std::string heard;
    bool all = black_first;
    using Event = reshade::addon_event;
    const auto way = [&](const char* name, float light, const std::function<bool(reshade::api::resource, reshade::api::resource)>& fire) {
      const auto from = texture_of(filled(light).Get());
      const bool stopped = fire(handle(from), handle(texture_of(elsewhere.Get()))) || fire(handle(from), handle(to));
      context->CopyResource(to.Get(), from.Get());
      const bool drawn = frame();
      const bool right = std::abs(ReadCube(sky::internal::state.filtered.view.Get(), 0)[0][0] - light) <= 1e-3f;
      const bool anew = made_anew();
      // The same event for another texture: nothing.
      fire(handle(from), handle(texture_of(elsewhere.Get())));
      const bool other_kept = frame() && !made_anew();
      all = all && !stopped && drawn && right && anew && other_kept;
      heard += std::format(" {} {},", name, right && anew && other_kept);
    };
    const reshade::api::subresource_data nothing = {};
    way("a deferred context's UpdateSubresource", 0.25f, [&](auto, auto dest) { return Fire<Event::update_texture_region_command>(&commands, nothing, dest, 0u, nullptr); });
    way("UpdateSubresource", 0.5f, [&](auto, auto dest) { return Fire<Event::update_texture_region>(&mock_device, nothing, dest, 0u, nullptr); });
    way("CopyResource", 0.75f, [&](auto from, auto dest) { return Fire<Event::copy_resource>(&commands, from, dest); });
    way("CopySubresourceRegion", 1.f, [&](auto from, auto dest) { return Fire<Event::copy_texture_region>(&commands, from, 0u, nullptr, dest, 0u, nullptr, reshade::api::filter_mode::min_mag_mip_point); });
    sky::Uninstall();
    Bar(all && events.empty(), false, std::format("S8 a cube filled behind its first reflection:{} black before {}, no callback left {}", heard, black_first, events.empty()));
    cube = another;
    frame();
    made_anew();
  }

  // The game's own bindings: the draw's t52 and s8 in both draws of a frame, the compute stage's behind a build.
  const auto dummy = Storage(4, 4, DXGI_FORMAT_R32_FLOAT);
  const auto game_view = MakeSurface(4, 4, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  bool ours = true;
  bool back = true;
  sky::sky_draws.fetch_add(1);
  NewFrame();
  for (int draw = 0; draw < 2; ++draw) {
    SetRenderSize(scene.shot);
    BindReflectionPass(scene, pass);
    context->PSSetShaderResources(52, 1, game_view.srv.GetAddressOf());
    context->PSSetSamplers(8, 1, point_clamp.GetAddressOf());
    context->CSSetShader(scene_shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, game_view.srv.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, dummy.uav.GetAddressOf(), nullptr);
    context->CSSetSamplers(0, 1, point_clamp.GetAddressOf());
    const auto bound = [](UINT slot) {
      std::pair<ComPtr<ID3D11ShaderResourceView>, ComPtr<ID3D11SamplerState>> pair;
      context->PSGetShaderResources(slot, 1, pair.first.GetAddressOf());
      context->PSGetSamplers(8, 1, pair.second.GetAddressOf());
      return pair;
    };
    ours = nv::OnReflectionDraw(&commands, false) && bound(52) == std::pair{sky::internal::state.filtered.view, nv::internal::runtime.objects.trilinear_clamp} && ours;
    nv::OnReflectionDrawn(&commands, nullptr, nullptr, false);
    ComPtr<ID3D11ComputeShader> shader;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11UnorderedAccessView> uav;
    ComPtr<ID3D11SamplerState> sampler;
    context->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    context->CSGetShaderResources(0, 1, view.GetAddressOf());
    context->CSGetUnorderedAccessViews(0, 1, uav.GetAddressOf());
    context->CSGetSamplers(0, 1, sampler.GetAddressOf());
    back = back && bound(52) == std::pair{game_view.srv, point_clamp} && shader == scene_shader && view == game_view.srv && uav == dummy.uav && sampler == point_clamp;
    context->ClearState();
  }
  Bar(ours && back, false, std::format("S8 the game's bindings: ours in both draws of a frame {}, the game's back {}", ours, back));

  // Refused, and no cube at all: the game's march.
  cube.Reset();
  const bool without = !frame();
  cube = game_cube;
  Off();
  auto** table = *reinterpret_cast<void***>(device.Get());
  constexpr size_t CREATE_TEXTURE_2D = 5;  // ID3D11DeviceVtbl
  DWORD protection = 0;
  Must(VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), PAGE_READWRITE, &protection) ? S_OK : E_FAIL, "the device's table");
  real_create_cube = reinterpret_cast<CreateCube>(std::exchange(table[CREATE_TEXTURE_2D], reinterpret_cast<void*>(&RefusingSkies)));
  refuse_skies = true;
  const int lines = log_lines;
  const bool refused = !frame() && !frame();
  refuse_skies = false;
  bool waits = true;
  for (int turn = 0; turn < 58; ++turn) waits = !frame() && waits;
  const bool by_itself = frame();
  const int said = log_lines - lines;
  // Another view in that frame, refused: the first one's textures went with it, so no blur may ask for them.
  refuse_skies = true;
  sky::sky_draws.fetch_add(1);
  const Pass twin = MakePass(scene, false);
  const bool second = DrawReflections(scene, twin, false);
  Unbind();
  refuse_skies = false;
  BlurContext blur = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[0]};
  const bool taken = nv::internal::OnBlurDraw(blur).finalize_callback != nullptr;
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(real_create_cube);
  VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), protection, &protection);
  Bar(without && refused && waits && by_itself && said == 1, false,
      std::format("S8 without a cube the game's march {}; its textures refused: the game's march {}, {} log line(s), waits on {}, there by itself in the 60th frame {}", without, refused, said, waits, by_itself));
  Bar(!second && !taken, false, std::format("S8 a frame's second view refused behind its first: the game's march {}, the game's blurs {}", !second, !taken));

  // Nothing of the game's held behind the method's end.
  cube = another;
  Off();
  context->ClearState();
  context->Flush();
  ComPtr<ID3D11Resource> texture;
  another->GetResource(texture.GetAddressOf());
  const ULONG before = References(texture.Get());
  frame();
  const ULONG held = References(texture.Get());
  Off();
  context->ClearState();
  context->Flush();
  Bar(held > before && References(texture.Get()) == before, false, std::format("S8 references on the game's cube: {} before, {} with the method, {} behind it", before, held, References(texture.Get())));
  cube = game_cube;
}

}  // namespace
