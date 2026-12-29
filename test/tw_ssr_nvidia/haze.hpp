/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's haze in the screen's reflections (src/games/twattila/ssr_haze.hlsli), for tw_ssr_nvidia and tw_ssr_amd: a weather, a sky whose
// every direction has its own colour, and what a mirror floor shows of a wall behind that haze, in doubles, from the exact mirror
// and never from our shaders.
// NVIDIA room: looked at N\z594's list A to G: none draws reflections from the screen under a fog whose thickness changes with the height.
// So these tests' own floor and wall (scene.cs kind 2); the curve itself is held against the game's own draw in tw_battle_fog.
#pragma once

#include <DirectXPackedVector.h>

#include "../tw_haze_curve.hpp"
#include "./pass.hpp"

namespace {

// Texels 10 to 12 at Fog Strength `strength`; without the mark: a frame without the game's fog.
tw_haze::Fog Weather(float strength, bool marked = true) {
  return {{{0.4f, 0.7f, 1.1f, 30.f}, {0.45f, 1.f / 40.f, -1.f, 0.7f}, {1.f / 25.f, 0.37f, strength, marked ? tw_haze::FOG_MARK : 0.f}}};
}

// A direction's light in the sky: 0.7 + 0.6 x its own three numbers.
std::array<double, 3> SkyLight(const tw_haze::Place& direction) {
  const double length = std::hypot(direction[0], direction[1], direction[2]);
  return {0.7 + 0.6 * direction[0] / length, 0.7 + 0.6 * direction[1] / length, 0.7 + 0.6 * direction[2] / length};
}

// That sky, 64 texels a side; `level`: as its second level, the first one black, and the view (a plain cube, as the game's) from it on.
ComPtr<ID3D11ShaderResourceView> MakeSky(UINT level) {
  constexpr UINT SIDE = 64;
  using Texel = std::array<uint16_t, 4>;
  const std::vector<Texel> black(size_t{SIDE} * SIDE * 4, Texel{});
  std::array<std::vector<Texel>, 6> faces;
  std::vector<D3D11_SUBRESOURCE_DATA> data;
  for (int face = 0; face < 6; ++face) {
    faces[face].resize(size_t{SIDE} * SIDE);
    for (UINT y = 0; y < SIDE; ++y) {
      for (UINT x = 0; x < SIDE; ++x) {
        const double u = (x + 0.5) / SIDE * 2. - 1.;
        const double v = (y + 0.5) / SIDE * 2. - 1.;
        const std::array<tw_haze::Place, 6> along = {{{1., -v, -u}, {-1., -v, u}, {u, 1., v}, {u, -1., -v}, {u, -v, 1.}, {-u, -v, -1.}}};  // D3D11's faces
        const auto light = SkyLight(along[face]);
        auto& texel = faces[face][size_t{y} * SIDE + x];
        for (int k = 0; k < 3; ++k) texel[k] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(light[k]));
        texel[3] = 0x3C00;
      }
    }
    if (level == 1) data.push_back({.pSysMem = black.data(), .SysMemPitch = SIDE * 2 * sizeof(Texel)});
    data.push_back({.pSysMem = faces[face].data(), .SysMemPitch = SIDE * sizeof(Texel)});
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE << level, .Height = SIDE << level, .MipLevels = level + 1, .ArraySize = 6, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                     .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  ComPtr<ID3D11Texture2D> texture;
  Must(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()), "the sky");
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE, .TextureCube = {.MostDetailedMip = level, .MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf()), "the sky's view");
  return view;
}

// What the marches bind at t8 and t9. Null: no haze.
struct Haze {
  ComPtr<ID3D11ShaderResourceView> numbers;
  ComPtr<ID3D11ShaderResourceView> sky;
};

Haze MakeHaze(const tw_haze::Fog& weather) {
  std::array<std::array<float, 4>, 16> texels = {};
  std::ranges::copy(weather, texels.begin() + tw_haze::FOG_TEXEL);
  static const auto SKY = [] {
    ComPtr<ID3D11Resource> texture;
    MakeSky(0)->GetResource(texture.GetAddressOf());
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY, .TextureCubeArray = {.MipLevels = 1, .NumCubes = 1}};
    ComPtr<ID3D11ShaderResourceView> view;
    Must(device->CreateShaderResourceView(texture.Get(), &desc, view.GetAddressOf()), "the sky as an array");
    return view;
  }();
  return {.numbers = MakeSurface(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, texels.data(), 16).srv, .sky = SKY};
}

// The haze between `start` and `hit` as the eye at `eye` sees it: what it leaves of the light, and its own.
struct Between {
  double left = 1.;
  std::array<double, 3> own = {};
};

Between HazeBetween(const tw_haze::Fog& weather, const tw_haze::Place& eye, const tw_haze::Place& start, const tw_haze::Place& hit) {
  const double strength = weather[2][2];
  const auto opacity = [&](double way, double across, double height) {
    return 1. - std::pow(std::max(1. - tw_haze::Opacity(weather, way, across, height), 0.001), strength);
  };
  const tw_haze::Place leg = {hit[0] - start[0], hit[1] - start[1], hit[2] - start[2]};
  const double before = std::hypot(start[0] - eye[0], start[1] - eye[1], start[2] - eye[2]);
  const double before_across = std::hypot(start[0] - eye[0], start[2] - eye[2]);
  const double way = before + std::hypot(leg[0], leg[1], leg[2]);
  Between made;
  made.left = std::min((1. - opacity(way, before_across + std::hypot(leg[0], leg[2]), hit[1])) / std::max(1. - opacity(before, before_across, start[1]), 1. / 1024.), 1.);
  const double toward_sky = std::clamp(2. * tw_haze::Amount(weather, way, hit[1]) * weather[2][1], 0., 1.);
  const auto sky = SkyLight({leg[0], std::max(leg[1], 0.), leg[2]});
  for (int k = 0; k < 3; ++k) made.own[k] = (weather[0][k] + toward_sky * (sky[k] - weather[0][k])) * (1. - made.left);
  return made;
}

Shot HazeShot(float yaw, float roughness) { return {.name = "haze", .kind = 2, .eye = {0.f, 10.f, 0.f}, .yaw = yaw, .pitch = 5.f, .roughness = roughness}; }

struct HazeJudged {
  size_t count = 0;
  size_t good = 0;
  double middle = 0.;  // the error most in the middle
  [[nodiscard]] double Share() const { return 100. * static_cast<double>(good) / static_cast<double>(std::max<size_t>(count, 1)); }
  [[nodiscard]] bool Passes() const { return count >= 100000 && static_cast<double>(good) >= 0.999 * static_cast<double>(count); }
  [[nodiscard]] bool Escapes() const { return count < 100000 || 2 * good >= count; }  // a planted fault: caught on more than half
};

// Every texel of the floor whose exact mirrored ray meets the wall 1 to 38 m high, on the screen and at most 60 m to the side.
// `error(texel, haze)`: its relative error, below 0 where the method has no hit.
HazeJudged JudgeHaze(const Shot& shot, bool half_size, float strength, double bar, const std::function<double(size_t, const Between&)>& error) {
  const Matrix view = View(shot);
  const auto weather = Weather(strength);
  const tw_haze::Place eye = {shot.eye[0], shot.eye[1], shot.eye[2]};
  const UINT by = half_size ? 2 : 1;
  const UINT across = (shot.view[0] + by - 1) / by;
  const UINT down = (shot.view[1] + by - 1) / by;
  HazeJudged judged;
  std::vector<float> errors;
  for (UINT y = 0; y < down; ++y) {
    for (UINT x = 0; x < across; ++x) {
      const UINT pixel_x = half_size ? std::min(x * 2 + (y & 1u), shot.view[0] - 1) : x;
      const UINT pixel_y = half_size ? std::min(y * 2 + (x & 1u), shot.view[1] - 1) : y;
      const std::array<double, 3> along = {((pixel_x + 0.5) / shot.view[0] * 2. - 1.) / SCALE_X, (1. - (pixel_y + 0.5) / shot.view[1] * 2.) / SCALE_Y, 1.};
      tw_haze::Place ray = {};
      for (int k = 0; k < 3; ++k) ray[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
      if (ray[1] >= -1e-6) continue;
      const double to_floor = -eye[1] / ray[1];
      const tw_haze::Place start = {eye[0] + to_floor * ray[0], 0., eye[2] + to_floor * ray[2]};
      if (start[2] >= 60. || ray[2] <= 1e-9) continue;
      const double to_wall = (60. - start[2]) / ray[2];
      const tw_haze::Place hit = {start[0] + to_wall * ray[0], -to_wall * ray[1], 60.};
      if (hit[1] <= 1. || hit[1] >= 38. || std::abs(hit[0]) > 60.) continue;
      std::array<double, 3> seen = {};
      for (int axis = 0; axis < 3; ++axis) {
        for (int k = 0; k < 3; ++k) seen[axis] += (hit[k] - eye[k]) * view[k][axis];
      }
      if (seen[2] <= 0. || std::abs(seen[0] * SCALE_X / seen[2]) >= 0.999 || std::abs(seen[1] * SCALE_Y / seen[2]) >= 0.999) continue;
      const double apart = error(size_t{y} * across + x, HazeBetween(weather, eye, start, hit));
      if (apart < 0.) continue;
      ++judged.count;
      judged.good += (apart <= bar) ? 1 : 0;
      errors.push_back(static_cast<float>(apart));
    }
  }
  if (!errors.empty()) {
    std::ranges::nth_element(errors, errors.begin() + static_cast<ptrdiff_t>(errors.size() / 2));
    judged.middle = errors[errors.size() / 2];
  }
  return judged;
}

// The largest of three channels' relative errors.
double Apart(const std::array<double, 3>& got, const std::array<double, 3>& truth) {
  double worst = 0.;
  for (int k = 0; k < 3; ++k) worst = std::max(worst, std::abs(got[k] - truth[k]) / truth[k]);
  return std::isfinite(worst) ? worst : 1e9;
}

template <typename Texel>
size_t DifferentTexels(const std::vector<Texel>& a, const std::vector<Texel>& b, const std::function<bool(size_t)>& asked) {
  size_t count = 0;
  for (size_t index = 0; index < a.size(); ++index) count += (asked(index) && std::memcmp(&a[index], &b[index], sizeof(Texel)) != 0) ? 1 : 0;
  return count;
}

// A file of the add-on's shaders with `from`, which it holds once, taken for `to`: for Compile's `files`.
std::pair<const std::string, std::string> Changed(const std::string& name, const std::string& from, const std::string& to) {
  const auto bytes = ReadFile(repo_root + "/src/games/twattila/" + name);
  std::string text(bytes.begin(), bytes.end());
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
    std::printf("FAIL setup: '%s' not once in %s\n", from.c_str(), name.c_str());
    std::exit(1);
  }
  return {"./" + name, text.replace(at, from.size(), to)};
}

}  // namespace
