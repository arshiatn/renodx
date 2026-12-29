/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The drawn triangle's rules (R-2725 N2b) where sky.hpp and temporal.hpp do not ask them: in the hybrid's own passes (rt_path.cs_6_5.hlsl) and in the exact picture
// (rt_reference.cs_6_5.hlsl) on this program's pictures, and for a shining plant in the module. The scenes are turned so that the triangle lies level and the pixel's
// normal leans as it leans from the triangle; its ground has triangles as small as the game's (picture.hpp SkyScene FIELD).
//   P7b  one sheet seen from behind, its pixel holding its front's normal, in the exact picture: the whole sky (1 +- 2 %), by its own start and by the helper's;
//        with the sun on its front the game's sun light by that front's normal (+- 2 %), none with the sun on the side the camera sees.
//        And an overhang's normal, 115 degrees from its triangle: the open sky's share about it bent (tw_drawn_normal.hpp SolidShare), +- 2 %, by both starts.
//   P7c  a standing card, the pixel's normal straight up, F0 0.04, roughness 0.5, sky above and below, seen from 20 degrees over the ground: the shine's light the
//        same with the plant's bit and without it (1 %) in the hybrid's whole reflections and in the module; the matte light 1 +- 2 % with it, without it a solid's, about
//        the bent normal (SolidShare, 0.78; not bent it was 0.5), +- 2 %, in the hybrid and in the module's frames without the shine. In a frame with it a solid's matte
//        light is the sum of shine.hpp over that normal, and a plant's what the shine leaves of 1.
//   P8   no first ray of the hybrid's paths ends on its own pixel's triangle or behind it.
// The planted faults are texts changed in the shaders (gpu.hpp Fault).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <tuple>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../tw_drawn_normal.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./shine.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class FaceTest {
 public:
  FaceTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  void Run() {
    // The game's reflection cube, 2 from everywhere, as shine.hpp's.
    environment_ = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> twos(16, {0x4000, 0x4000, 0x4000, 0x3C00});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(environment_.Get(), side, twos.data(), 8);
    if (!gpu_->Execute()) return Check(false, "Faces: the cube");
    ExactSheet({.name = "a sheet seen from behind", .shown = "float3(0.f,-1.f,0.f)", .normal = {0., -1., 0.}, .yaw = 0.3});
    const double length = std::hypot(0.43, 0.9);
    ExactSheet({.name = "an overhang's normal over its triangle", .shown = "float3(0.f,-0.43f,0.9f)", .normal = {0., -0.43 / length, 0.9 / length}, .yaw = 0.3 + 3.14159265358979,
                .own_planted = "if (!primary.face.plant) normal = NrdNormal(normal, primary.face.normal, Camera() - surface);",
                .helper_planted = "if (!face.plant) normal = NrdNormal(normal, face.normal, Camera() - position.xyz);"});
    ExactSun();
    FirstRays();
    HybridCard();
    ModuleCard();
  }

 private:
  static constexpr uint32_t FRAMES = 4;
  static constexpr double SHINE_LIMIT = 0.01;
  static constexpr double MATTE_LIMIT = 0.02;

  // rt_path.hlsli's.
  static constexpr uint32_t PATH_REFLECTIONS = 2;
  static constexpr uint32_t PATH_REUSE = 1024;
  static constexpr uint32_t PATH_REFLECT_WHOLE = 2048;
  static constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536;

  static PtConstants ConstantsAt(uint32_t index, const PictureCamera& camera) { return MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = index, .eye = camera.eye}); }
  static std::vector<uint32_t> LevelTriangle(bool plant) { return std::vector<uint32_t>(PICTURE_PIXELS, tw_test::DrawnNormal({0., 1., 0.}, plant)); }
  static std::array<double, 3> ToEye(const Row4& at, const Row4& eye) { return {(double{eye[0]} - at[0]) / at[3], (double{eye[1]} - at[1]) / at[3], (double{eye[2]} - at[2]) / at[3]}; }

  // Level ground under a sky of 1 from everywhere, every pixel's normal the same.
  Picture Level(const std::string& normal) const {
    Picture picture(gpu_, repository_, include_);
    picture.lamps_lit = false;
    picture.sun_up = false;
    picture.sky_cube = std::array<float, 6>{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS", "PICTURE_ONE_NORMAL=" + normal};
    return picture;
  }

  // A solid's normal in the exact picture (REF_PATHS): the open sky's share about it as the light takes it, by the picture's own start and by the helper's. Planted: each start's line.
  struct Sheet {
    const char* name;
    std::string shown;  // the pixels' normal
    std::array<double, 3> normal;
    double yaw;
    const char* own_planted = "";  // not turned at all, or turned and not bent
    const char* helper_planted = "";
  };
  void ExactSheet(const Sheet& sheet) const {
    constexpr uint32_t REF_FULL = 0;  // rt_reference.hlsli's
    constexpr uint32_t REF_SAME_START = 1;
    constexpr uint32_t REF_DRAWN_NORMAL = 1u << 20;
    constexpr uint32_t REF_STATE_WORDS = 260;
    constexpr uint32_t SAMPLES = 16;
    const Fault own_start = {"rt_reference.cs_6_5.hlsl", "if (!primary.face.plant) normal = LobeNormal(normal, primary.face.normal, normalize(Camera() - surface));", sheet.own_planted};
    const Fault helper_start = {"rt_path.hlsli", "if (!face.plant) normal = LobeNormal(normal, face.normal, normalize(Camera() - position.xyz));", sheet.helper_planted};
    const PictureCamera camera = PictureCameraAt({0., 3., 0.}, sheet.yaw, -0.7);
    Picture picture = Level(sheet.shown);
    if (!picture.CreateUnderSky(SkyScene::FIELD) || !picture.SetDrawnNormals(LevelTriangle(false))) return Check(false, "Faces, a sheet in the exact picture: the scene");
    picture.shared_defines = {"PATH_REGIR"};
    const ComPtr<ID3D12Resource> state = gpu_->Writable(uint64_t{REF_STATE_WORDS} * 4);
    picture.added["ref_state"] = {.resource = state.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = REF_STATE_WORDS};
    picture.more_constants["ReferenceParameters"] = std::vector<uint8_t>(80);
    for (const auto& [name, variant, fault] : {std::tuple{"by its own start", REF_FULL, own_start}, std::tuple{"by the helper's start", REF_SAME_START, helper_start}}) {
      for (const bool planted : {false, true}) {
        const ComPtr<ID3D12Resource> sums = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
        picture.added["ref_group_sum"] = {.resource = sums.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
        picture.more_constants["Reference"] = BytesOf(std::array<uint32_t, 8>{variant | REF_DRAWN_NORMAL, SAMPLES, 0, 0, SAMPLES, 300, PICTURE_WIDTH, PICTURE_HEIGHT});
        picture.fault.reset();
        if (!picture.Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "Faces, a sheet in the exact picture: its G-buffer");
        if (planted) {
          picture.fault = fault;
        }
        if (!picture.Run("rt_reference.cs_6_5.hlsl", {"REF_PATHS"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "Faces, a sheet in the exact picture: the kernel");
        const std::vector<Row4> positions = picture.Positions();
        const std::vector<Row4> summed = gpu_->ReadTexture<Row4>(sums.Get(), sizeof(Row4));
        double light = 0.;
        double samples = 0.;
        double expected = 0.;
        for (size_t pixel = 0; pixel < summed.size(); ++pixel) {
          if (positions[pixel][3] <= 0.f) continue;
          light += summed[pixel][1];
          samples += summed[pixel][3];
          expected += summed[pixel][3] * tw_test::SolidShare(sheet.normal, ToEye(positions[pixel], camera.eye));
        }
        const std::string text = std::format("P7b {} in the exact picture, {}: {:.5f} of the open sky for {:.5f} ({:.0f} samples)", sheet.name, name, light / std::max(samples, 1.), expected / std::max(samples, 1.), samples);
        const bool enough = samples >= double{SAMPLES} * PICTURE_PIXELS / 2;
        Check(enough && (planted ? light < 0.6 * expected : std::abs((light / expected) - 1.) <= MATTE_LIMIT), (planted ? "PLANTED its normal as it came, or turned and not bent, is found: " : "") + text);
      }
    }
  }

  // The game's sun on that sheet: its own shader multiplies by the front's normal, unturned, so it lights the sheet from the front alone, and the light shows on both sides.
  void ExactSun() const {
    constexpr uint32_t REF_SUN = 11;  // rt_reference.hlsli's
    constexpr uint32_t REF_DRAWN_NORMAL = 1u << 20;
    constexpr uint32_t REF_STATE_WORDS = 260;
    constexpr uint32_t SAMPLES = 4;
    constexpr double GREEN = 2.8;  // Picture::Run's sun
    struct Look {
      const char* name;
      float height;  // the sun's direction: below, on the sheet's front, or above
      double cosine;
      std::optional<Fault> fault;
    };
    const PictureCamera camera = PictureCameraAt({0., 3., 0.}, 0.3, -0.7);
    for (const Look& look : {Look{.name = "P7b the sun on a sheet's front, seen from behind", .height = -0.8f, .cosine = 0.8}, Look{.name = "P7b the sun on a sheet's back, seen from there", .height = 0.8f, .cosine = 0.},
                             Look{.name = "PLANTED the sun by the turned normal, is found", .height = -0.8f, .cosine = 0.8, .fault = Fault{"rt_reference.cs_6_5.hlsl", "any(game_normal != 0.f) ? game_normal : normal;", "normal;"}},
                             Look{.name = "PLANTED the sun's ray from the camera's side, is found", .height = -0.8f, .cosine = 0.8, .fault = Fault{"rt_reference.hlsli", "start = RefStartToward(front, primary, toward_sun);", "start = front;"}}}) {
      Picture picture = Level("float3(0.f,-1.f,0.f)");
      picture.sun_up = true;
      picture.game_sun_given = true;
      picture.sun_direction = {0.36f, look.height, 0.48f};
      if (!picture.CreateUnderSky(SkyScene::FIELD) || !picture.SetDrawnNormals(LevelTriangle(false))) return Check(false, "Faces, the sun on a sheet: the scene");
      picture.shared_defines = {"PATH_REGIR"};
      const ComPtr<ID3D12Resource> state = gpu_->Writable(uint64_t{REF_STATE_WORDS} * 4);
      picture.added["ref_state"] = {.resource = state.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = REF_STATE_WORDS};
      const ComPtr<ID3D12Resource> sums = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      picture.added["ref_group_sum"] = {.resource = sums.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
      picture.more_constants["ReferenceParameters"] = std::vector<uint8_t>(80);
      picture.more_constants["Reference"] = BytesOf(std::array<uint32_t, 8>{REF_SUN | REF_DRAWN_NORMAL, SAMPLES, 0, 0, SAMPLES, 300, PICTURE_WIDTH, PICTURE_HEIGHT});
      if (!picture.Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "Faces, the sun on a sheet: its G-buffer");
      picture.fault = look.fault;
      if (!picture.Run("rt_reference.cs_6_5.hlsl", {"REF_PATHS"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "Faces, the sun on a sheet: the kernel");
      double light = 0.;
      double samples = 0.;
      for (const Row4& sum : gpu_->ReadTexture<Row4>(sums.Get(), sizeof(Row4))) {
        light += sum[1];
        samples += sum[3];
      }
      const double expected = GREEN * look.cosine;
      const double mean = light / std::max(samples, 1.);
      const bool enough = samples >= double{SAMPLES} * PICTURE_PIXELS / 2;
      Check(enough && (look.fault ? mean < 0.1 * expected : std::abs(mean - expected) <= MATTE_LIMIT * GREEN * 0.8), std::format("{}: {:.5f} for {:.5f} ({:.0f} samples)", look.name, mean, expected, samples));
    }
  }

  void FirstRays() const {
    // The least share of directions under their triangle, or the picture asks nothing: half of what it holds (0.904 %, 225 of 24898). A bent normal sends fewer there than
    // an unbent one (252, 1.012 %).
    constexpr double LEAST_UNDER = 0.0045;
    const Fault no_rule = {"rt_path.hlsli", "if (UnderFace(FaceToward(face, normal, direction, sheet_share), direction)) {\n      // Under a solid's triangle: no ray", "if (false) {\n      // Under a solid's triangle: no ray"};
    // The same rays from the camera's side of the triangle: they end on it. Between the start and the question stands the drawn lobe's own (asleep here).
    const std::string between =
        "    float3 sample_light = 0.f;\n"
        "#if defined(SHINE_FROM_BOUNCE) && defined(SHINE_DRAWN_LOBE)\n"
        "    // The shine has asked its plane in its weight. Turned for a cloth's other side by the matte light's normal, the triangle would swallow its flat draws.\n"
        "    if (!shine.drew && UnderFace(FaceToward(face, normal, direction, sheet_share), direction)) {\n"
        "#else\n";
    const Fault onto_it = {"rt_path.hlsli", "const float3 start = RayStart(ray_origin, face, direction);\n" + between + "    if (UnderFace(FaceToward(face, normal, direction, sheet_share), direction)) {\n      // Under a solid's triangle: no ray",
                           "const float3 start = OffsetRay(ray_origin, face.normal, face.normal);\n" + between + "    if (false) {\n      // Under a solid's triangle: no ray"};
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    struct Look {
      const char* name;
      std::vector<std::string> picture;
      std::optional<Fault> fault;
    };
    size_t under = 0;  // of the picture as it is: what each planted fault has to send
    for (const Look& look : {Look{.name = "as it is"}, Look{.name = "the face's own normal", .picture = {"PICTURE_FLAT"}}, Look{.name = "PLANTED no face rule, is found", .fault = no_rule},
                             Look{.name = "PLANTED no face rule, onto the triangle, is found", .fault = onto_it}}) {
      Picture picture(gpu_, repository_, include_);
      picture.more_defines = look.picture;
      if (!picture.Create() || !picture.Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "P8: the picture");
      const std::vector<Row4> positions = picture.Positions();
      if (!picture.SetDrawnNormals(TemporalTest::DrawnPlanes(positions, camera.eye))) return Check(false, "P8: its triangles");
      std::array<ComPtr<ID3D12Resource>, 2> hits;
      std::array<ComPtr<ID3D12Resource>, 2> lights;
      std::array<ComPtr<ID3D12Resource>, 2> starts;
      for (size_t set = 0; set < 2; ++set) {
        hits[set] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
        lights[set] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
        starts[set] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
        picture.added[std::format("reuse_samples[{}]", set)] = {.resource = hits[set].Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
        picture.added[std::format("reuse_data[{}]", set)] = {.resource = lights[set].Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT};
        picture.added[std::format("surface_origins[{}]", set)] = {.resource = starts[set].Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
      }
      const ComPtr<ID3D12Resource> normals = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      picture.added["surface_normal"] = {.resource = normals.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
      picture.shared_defines = {"PATH_REGIR"};
      picture.fault = look.fault;
      picture.more_path_flags = PATH_REUSE;
      if (!picture.Run("rt_path.cs_6_5.hlsl", {"PATH_ONE_SAMPLE", "GI_RTXDI"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "P8: the paths");
      // The paths' own samples lie in set 0, and without PATH_REUSE_PARITY this frame's origins too.
      const std::vector<Row4> hit = gpu_->ReadTexture<Row4>(hits[0].Get(), sizeof(Row4));
      const std::vector<Row4> origin = gpu_->ReadTexture<Row4>(starts[0].Get(), sizeof(Row4));
      const std::vector<std::array<uint32_t, 4>> light = gpu_->ReadTexture<std::array<uint32_t, 4>>(lights[0].Get(), 16);
      size_t rays = 0;
      size_t none = 0;  // directions under the triangle, marked as the paths mark them: no light, a point as far on as a miss's (rt_path.hlsli GI_SKY_DISTANCE)
      size_t own = 0;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const size_t axis = (positions[pixel][3] > 0.f) ? TemporalTest::PlaneOf(positions[pixel]) : 3;
        if (axis == 3) continue;
        const double side = (camera.eye[axis] >= positions[pixel][axis]) ? 1. : -1.;
        const std::array<double, 3> way = {double{hit[pixel][0]} - origin[pixel][0], double{hit[pixel][1]} - origin[pixel][1], double{hit[pixel][2]} - origin[pixel][2]};
        const bool dark = light[pixel][0] == 0 && (light[pixel][1] & 0xFFFFu) == 0;
        ++rays;
        if (dark && way[axis] * side <= 0. && std::abs((std::hypot(way[0], way[1], way[2]) / 50000.) - 1.) <= 2e-3) {
          ++none;
        } else {
          // Before the triangle by more than the numbers' own error, a sixteenth of a ray's step off it (rt_scene.hlsli OffsetRay: the eye's distance / 65536): the ray left it.
          // A thing that stands on the ground is rightly met less than a millimetre over it.
          const double height = (double{hit[pixel][axis]} - positions[pixel][axis]) * side;
          const double length = std::hypot(way[0], way[1], way[2]);
          const bool on_it = height <= (double{positions[pixel][3]} + length) / 1048576.;
          own += on_it ? 1 : 0;
          if (!look.fault && height < 1e-3) {
            std::printf("     told: pixel %zu, axis %zu, %s its triangle, %.6g m over it, %.6g m long, from %.9g %.9g %.9g to %.9g %.9g %.9g\n", pixel, axis, on_it ? "on or behind" : "before", height, length, positions[pixel][0], positions[pixel][1], positions[pixel][2], hit[pixel][0], hit[pixel][1], hit[pixel][2]);
          }
        }
      }
      if (!look.fault && look.picture.empty()) under = none;
      const std::string text = std::format("P8 the hybrid's first rays, {}: {} of {} end on their own triangle or behind it, {} more would have and were not sent", look.name, own, rays, none);
      if (look.fault) {
        Check(rays >= 10000 && static_cast<double>(own) > LEAST_UNDER * static_cast<double>(rays) && own == under && none == 0, text);
      } else {
        Check(rays >= 10000 && own == 0 && (!look.picture.empty() || static_cast<double>(none) > LEAST_UNDER * static_cast<double>(rays)), text);
      }
    }
  }

  // The standing card: seen steeply from its front, for the scene is turned with its triangle.
  Picture Card() const {
    Picture picture = Level("float3(0.f,0.f,-1.f)");
    picture.more_defines.insert(picture.more_defines.end(), {"PICTURE_ONE_COLOUR", "PICTURE_F0=0.2314f"});  // roughness 0.5; the code of 0.04
    picture.added = {{"environment", {.resource = environment_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}};
    return picture;
  }
  static PictureCamera CardCamera() { return PictureCameraAt({0., 3., 0.}, 0., -70. * 3.14159265358979 / 180.); }
  // The pixels whose eye stands 12 to 28 degrees over the ground, which lies square to the card's normal (0, 0, -1).
  static std::vector<size_t> CardPixels(const std::vector<Row4>& positions, const Row4& eye) {
    std::vector<size_t> pixels;
    for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
      if (positions[pixel][3] <= 0.f) continue;
      const double up = (double{positions[pixel][2]} - eye[2]) / positions[pixel][3];
      if (up >= std::sin(12. * 3.14159265358979 / 180.) && up <= std::sin(28. * 3.14159265358979 / 180.)) pixels.push_back(pixel);
    }
    return pixels;
  }
  // What a standing solid's matte light keeps of an even sky.
  static double SolidMatte(const std::vector<Row4>& positions, const Row4& eye, const std::vector<size_t>& pixels) {
    double sum = 0.;
    for (const size_t pixel : pixels) sum += tw_test::SolidShare({0., 0., -1.}, ToEye(positions[pixel], eye));
    return sum / static_cast<double>(pixels.size());
  }
  static double MeanAt(const std::vector<Row4>& light, const std::vector<size_t>& pixels) {
    double sum = 0.;
    for (const size_t pixel : pixels) sum += light[pixel][1];
    return sum / static_cast<double>(std::max<size_t>(pixels.size(), 1));
  }
  static Fault BitNotRead() { return {"rt_scene.hlsli", "face.plant = texel == 0xFFFFFFFFu || (texel < 0xFFFF0000u && (texel & 0x10000u) != 0u);", "face.plant = false;"}; }

  void HybridCard() const {
    const Fault bit_lets_shine_through = {"rt_path.hlsli", "if (plane_ends && !off_facet && dot(plane, direction) < 0.f) continue;", "if (plane_ends && !off_facet && !face.plant && dot(plane, direction) < 0.f) continue;"};
    const PictureCamera camera = CardCamera();
    Picture picture = Card();
    picture.shared_defines = {"PATH_REGIR"};
    picture.path_samples = 16;
    if (!picture.CreateUnderSky(SkyScene::FIELD) || !picture.Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "P7c, the hybrid: the scene");
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<size_t> pixels = CardPixels(positions, camera.eye);
    if (pixels.size() < 1000) return Check(false, std::format("P7c, the hybrid: {} pixels", pixels.size()));
    const double matte = SolidMatte(positions, camera.eye, pixels);
    const auto light = [&](bool shine, bool plant, const std::optional<Fault>& fault) {
      picture.fault = fault;
      picture.more_path_flags = shine ? (PATH_REFLECTIONS | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT) : 0u;
      const std::vector<std::string> defines = shine ? std::vector<std::string>{"REFLECT", "REFLECT_WHOLE_FORM"} : std::vector<std::string>{};
      if (!picture.SetDrawnNormals(LevelTriangle(plant)) || !picture.Run("rt_path.cs_6_5.hlsl", defines, ConstantsAt(2, camera), camera, camera)) {
        Check(false, "P7c, the hybrid: the kernel");
        return 0.;
      }
      return MeanAt(shine ? picture.Reflection() : picture.Bounce(), pixels);
    };
    const double solid = light(false, false, std::nullopt);
    const double plant = light(false, true, std::nullopt);
    Check(std::abs((solid / matte) - 1.) <= MATTE_LIMIT, std::format("P7c a standing solid's matte light, the hybrid: {:.5f} for {:.5f} ({} pixels)", solid, matte, pixels.size()));
    const double unbent = light(false, false, Fault{"rt_path.hlsli", "normal = LobeNormal(normal, face.normal, normalize(Camera() - position.xyz));", "normal = NrdNormal(normal, face.normal, Camera() - position.xyz);"});
    Check(std::abs((unbent / 0.5) - 1.) <= MATTE_LIMIT, std::format("PLANTED a standing solid's normal not bent, is found: its matte light, the hybrid: {:.5f}", unbent));
    Check(std::abs(plant - 1.) <= MATTE_LIMIT, std::format("P7c a standing plant's matte light, the hybrid: {:.5f} for 1", plant));
    const double unread = light(false, true, BitNotRead());
    Check(std::abs((unread / matte) - 1.) <= MATTE_LIMIT, std::format("PLANTED the plant's bit not read, is found: its matte light, the hybrid: {:.5f}", unread));
    const double solid_shine = light(true, false, std::nullopt);
    const double plant_shine = light(true, true, std::nullopt);
    const double through = light(true, true, bit_lets_shine_through);
    Check(solid_shine > 0. && std::abs((plant_shine / solid_shine) - 1.) <= SHINE_LIMIT, std::format("P7c a standing card's shine, the hybrid's whole reflections: {:.5f} with the plant's bit, {:.5f} without", plant_shine, solid_shine));
    Check(through > 1.02 * solid_shine, std::format("PLANTED a plant's reflections from under its triangle, are found: {:.5f} for {:.5f}", through, solid_shine));
  }

  void ModuleCard() const {
    const Fault shine_from_under = {"rt_rtxdi_pt_bridge.hlsli", "(!lobes.mirror && PtShineClearOfFace(surface, direction)) ? MaterialShineSplit(", "(!lobes.mirror) ? MaterialShineSplit("};
    const PictureCamera camera = CardCamera();
    Picture picture = Card();
    if (!picture.CreateUnderSky(SkyScene::FIELD) || !picture.Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return Check(false, "P7c, the module: the scene");
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<size_t> pixels = CardPixels(positions, camera.eye);
    if (pixels.size() < 1000) return Check(false, std::format("P7c, the module: {} pixels", pixels.size()));
    struct Shown {
      std::vector<double> matte;
      std::vector<double> shine;
    };
    // `seeds` runs of FRAMES frames more, every reuse on.
    const auto show = [&](bool shines, bool plant, const std::optional<Fault>& fault, uint32_t seeds, Shown* shown) {
      picture.fault = fault;
      if (!picture.SetDrawnNormals(LevelTriangle(plant))) return false;
      for (uint32_t seed = 0; seed < seeds; ++seed) {
        Chain chain(&picture);
        chain.frame.lobes = shines;
        chain.frame.shine_whole = shines;
        chain.frame.sky_first = true;
        twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
        chain.frame.arm = PtArm::UNBIASED;
        chain.Restart(900'000 + (static_cast<uint32_t>(shown->matte.size()) * 8));
        for (uint32_t number = 0; number < FRAMES; ++number) {
          if (!chain.WholeFrame(camera)) return false;
        }
        shown->matte.push_back(MeanAt(picture.Bounce(), pixels));
        shown->shine.push_back(shines ? MeanAt(picture.Reflection(), pixels) : 0.);
      }
      return true;
    };
    const auto judge = [&](const std::string& text, const std::vector<double>& light, double expected) {
      const Mean mean = MeanOf(light);
      Check(std::abs((mean.value / expected) - 1.) <= MATTE_LIMIT && mean.error * 3. <= MATTE_LIMIT * expected, std::format("{}: {:.5f} +- {:.5f} for {:.5f} ({} pixels, {} times)", text, mean.value, mean.error, expected, pixels.size(), light.size()));
    };

    Shown solid;
    Shown plant;
    Shown unread;
    Shown unbent;
    const Fault not_bent = {"rt_rtxdi_pt_bridge.hlsli", "PT_KEPT_NORMAL(LobeNormal(surface.normal, surface.face.normal,", "PT_KEPT_NORMAL(NrdNormal(surface.normal, surface.face.normal,"};
    if (!show(false, false, std::nullopt, 8, &solid) || !show(false, true, std::nullopt, 8, &plant) || !show(false, true, BitNotRead(), 8, &unread) || !show(false, false, not_bent, 8, &unbent)) return Check(false, "P7c, the module: the passes");
    const double matte = SolidMatte(positions, camera.eye, pixels);
    judge("P7c a standing solid's matte light, the module", solid.matte, matte);
    judge("P7c a standing plant's matte light, the module", plant.matte, 1.);
    judge("PLANTED the plant's bit not read, is found: its matte light, the module", unread.matte, matte);
    judge("PLANTED a standing solid's normal not bent, is found: its matte light, the module", unbent.matte, 0.5);

    solid = {};
    plant = {};
    const auto apart = [&](const Shown& with) {  // of the shine with the bit and without it
      const Mean a = MeanOf(with.shine);
      const Mean b = MeanOf(solid.shine);
      return Mean{(a.value / b.value) - 1., std::hypot(a.error / a.value, b.error / b.value)};
    };
    constexpr uint32_t MOST = 480;
    do {
      if (!show(true, false, std::nullopt, 16, &solid) || !show(true, true, std::nullopt, 16, &plant)) return Check(false, "P7c, the module's shine: the passes");
    } while (solid.shine.size() < MOST && !(apart(plant).error * 3. <= SHINE_LIMIT));
    const Mean off = apart(plant);
    Check(std::abs(off.value) <= SHINE_LIMIT && off.error * 3. <= SHINE_LIMIT, std::format("P7c a standing card's shine, the module: with the plant's bit {:+.3f} % +- {:.3f} of {:.5f} ({} times)", 100. * off.value, 100. * off.error, MeanOf(solid.shine).value, solid.shine.size()));
    const std::vector<uint8_t> roughness = picture.Roughness();
    double expected = 0.;
    double expected_plant = 0.;
    size_t summed = 0;
    for (size_t index = 0; index < pixels.size(); index += 16, ++summed) {
      const Row4& at = positions[pixels[index]];
      const auto sent = ShineTest::SentBy({0., 0., -1.}, {(double{camera.eye[0]} - at[0]) / at[3], (double{camera.eye[1]} - at[1]) / at[3], (double{camera.eye[2]} - at[2]) / at[3]}, roughness[pixels[index]] / 255., 0.04, 0.5, 100, [](const std::array<double, 3>&) { return 1.; });
      expected += sent.matte;
      expected_plant += sent.left;
    }
    judge("P7c a shining solid's matte light about the bent normal, the module", solid.matte, expected / static_cast<double>(summed));
    judge("P7c a shining plant's matte light, the module", plant.matte, expected_plant / static_cast<double>(summed));
    Shown through;
    if (!show(true, true, shine_from_under, 32, &through)) return Check(false, "P7c, the module's planted shine: the passes");
    const Mean more = apart(through);
    Check(more.value > 0.02 + (5. * more.error), std::format("PLANTED a plant's shine from under its triangle, is found: {:+.3f} % +- {:.3f}", 100. * more.value, 100. * more.error));
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
  ComPtr<ID3D12Resource> environment_;
};

}  // namespace tw_rt_pt
