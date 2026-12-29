/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
// helper.cpp's cell `all`, included inside its namespace. One frame with everything that shares the scene's lists: both trees' cards baked and placed
// for every ray, the hits' materials, a sheet of water with one, a torch, and the paths under NVIDIA's NRD, torches and paths in one REBLUR. A frame
// is the add-on's three requests: the trace, the torches' (RT_DI_BEFORE_BOUNCE), the Light Bounce at the render size. The paths are the ordinary
// ones: ReSTIR PT's 31 pipelines take minutes on a full PC, and the materials wait for its memory; it and the paths' shine beside the materials and
// that pair are under the layer in the plays of recordings (landing row layer_ford).
// Bars, written before any run:
//   - The trees come only once such frames run, so that each step of their bake lies in a trace with materials; then 24 whole frames with the cards.
//     Then the set at another size and 24 more. Then a request with rt_kept_frames 1, the next battle: no tree is baked behind it, both are again,
//     and 24 more. All of it within 90 s of the first frame.
//   - Every request of the counted frames is answered and the helper lit the torch in each (RT_DI_OK_LIGHTS).
//   - The log has the hits' materials made, the pair with "torches + paths" and both trees' cards, once none in between.
//   - No message of D3D12's debug layer.
#ifndef TEST_TW_TREE_CARDS_ALL_PARTS_HPP_
#define TEST_TW_TREE_CARDS_ALL_PARTS_HPP_

constexpr std::array<std::array<UINT, 2>, 2> SET_SIZES = {{{WIDTH, HEIGHT}, {800, 450}}};
constexpr uint32_t COUNTED = 24;
constexpr ULONGLONG PLAY_MS = 90000;
constexpr uint32_t WATER_CORNERS = CARD_ROWS + 4;  // behind the leafy tree's rows
constexpr uint32_t WATER_LAYOUT = 14;              // rt_material_inputs.hpp Layout::WATER
constexpr uint32_t FLOOR_MATERIAL = 0;
constexpr uint32_t WATER_MATERIAL = 1;

class AllParts {
 public:
  explicit AllParts(Host* host) : host_(*host) {
    // The materials' four buffers, shared as rt_material_table.hpp shares them.
    constexpr std::array<UINT, 4> BYTES = {bridge_api::RT_VERTEX_VALUES * bridge_api::RT_VERTEX_VALUE_BYTES, bridge_api::RT_INSTANCE_VALUES * bridge_api::RT_INSTANCE_VALUE_BYTES,
                                           bridge_api::RT_MATERIAL_CONSTANT_BYTES, bridge_api::RT_MOVING_VALUES * bridge_api::RT_VERTEX_VALUE_BYTES};
    std::array<uint64_t, 4> handles = {};
    for (size_t index = 0; index < BYTES.size(); ++index) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = BYTES[index], .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE,
                                      .MiscFlags = D3D11_RESOURCE_MISC_SHARED};
      ComPtr<IDXGIResource> resource;
      HANDLE handle = nullptr;
      Need(host_.device->CreateBuffer(&desc, nullptr, &buffers_[index]), "a buffer of the materials");
      Need(buffers_[index].As(&resource), "a buffer of the materials, shared");
      Need(resource->GetSharedHandle(&handle), "its handle");
      handles[index] = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
      const std::vector<uint8_t> zeros(std::min(BYTES[index], 65536u));  // more than anything here reads
      const D3D11_BOX start = {.right = static_cast<UINT>(zeros.size()), .bottom = 1, .back = 1};
      host_.context->UpdateSubresource(buffers_[index].Get(), 0, &start, zeros.data(), 0, 0);
    }
    no_places_[0].fill(0xFF);
    materials_ = {.vertex_values = handles[0], .instance_values = handles[1], .constants = handles[2], .values_generation = 1, .material_generation = 1,
                  .materials = records_, .places = no_places_, .surfaces = surfaces_, .moving_values = handles[3], .moving_surfaces = surfaces_, .capture_surfaces = capture_surfaces_,
                  .capture_values = capture_values_};
  }

  // The bridge's set at `size` with everything's textures, filled.
  void Open(const std::array<UINT, 2>& size) {
    size_ = size;
    Until("the set at another size", [&] { return Prepare(); });
    Fill();
    host_.MakeStaging();
  }

  // One frame that was traced; whether the torches' and the paths' requests were answered too and the torch was lit.
  bool Frame(uint32_t kept_frames, bool with_card) {
    auto& bridge = bridge_api::bridge;
    if (!Prepare()) End("the set went");
    host_.SendTree();
    const std::array<bridge_api::RtPlacement, 1> placed = {
        {{.key = trees::CardMeshKey(host_.own[1].head.species), .first_vertex = CARD_ROWS, .instances = 1, .flags = bridge_api::RT_PLACE_CARD}}};
    const std::array<float, 4> eye = {MIDDLE[0], EYE_HEIGHT, MIDDLE[1], 1.f};
    const bool without_materials = bridge_api::RefusesHitMaterials();  // the helper lets them wait, as for the add-on
    ++host_.frame;
    Until("an answer to the trace", [&] {
      return bridge_api::TraceScene(host_.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS | bridge_api::RT_AMBIENT_OCCLUSION | bridge_api::RT_DETAILS | bridge_api::RT_MICROMAPS
                                                                   | bridge_api::RT_LOCAL_LIGHTS | bridge_api::RT_NRD,
                                                          .kept_frames = kept_frames, .frame = host_.frame, .width = size_[0], .height = size_[1], .captures = captures_,
                                                          .lights = torch_places_, .light_colours = torch_colours_, .light_kinds = torch_kinds_,
                                                          .view_projection = host_.view_projection, .eye = eye, .placements = std::span(placed).first(with_card ? 1 : 0),
                                                          .light_size = 0.1f,
                                                          .scene_flags = bridge_api::RT_SCENE_KEEP_LAST | bridge_api::RT_SCENE_PATHS_FOLLOW | (with_card ? bridge_api::RT_SCENE_CARDS : 0u),
                                                          .di_flags = DI_FLAGS, .all_lights = torches_, .middle_grey = 0.18f,
                                                          .materials = without_materials ? bridge_api::MaterialRequest{} : materials_});
    });
    const bool torches = bridge_api::TraceDi(host_.context.Get(), {.frame = host_.frame, .width = size_[0], .height = size_[1],
                                                                   .di_flags = DI_FLAGS | bridge_api::RT_DI_BEFORE_BOUNCE});
    const bool paths = bridge_api::TraceBounce(host_.context.Get(), {.frame = host_.frame, .width = size_[0], .height = size_[1], .bounce_width = size_[0], .bounce_height = size_[1],
                                                                     .rays = 1, .range = 60.f, .view_projection = host_.view_projection, .eye = eye,
                                                                     .path_flags = bridge_api::RT_PATH_TRACING | bridge_api::RT_PATH_NRD | bridge_api::RT_PATH_AMBIENT
                                                                                   | bridge_api::RT_PATH_SUN_LIGHT | bridge_api::RT_PATH_SHARC | bridge_api::RT_PATH_TORCH_LIGHT,
                                                                     .path_bounces = 2, .path_samples = 1, .guides = true, .restir_flags = 1u << bridge_api::RT_RESTIR_SKY_FORM_SHIFT,
                                                                     .environment_size = bridge_api::RT_ENVIRONMENT_SIZE, .environment_count = 1});
    host_.writer.Present();
    host_.Look();  // it waits: a steady request comes back before the helper has run it
    return torches && paths && !without_materials && (std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_acquire) & bridge_api::RT_DI_OK_LIGHTS) != 0;
  }

  // Frames until `reached`; false: not within PLAY_MS of the first one.
  bool FramesUntil(bool with_card, const auto& reached) {
    if (first_ == 0) {
      Frame(KEPT_FRAMES, with_card);
      first_ = GetTickCount64();
    }
    for (; !reached(); Sleep(10)) {
      if (GetTickCount64() > first_ + PLAY_MS) return false;
      Frame(KEPT_FRAMES, with_card);
    }
    return true;
  }
  void Counted(const char* where) {
    uint32_t whole = 0;
    for (uint32_t frame = 0; frame < COUNTED; ++frame) whole += Frame(KEPT_FRAMES, true) ? 1 : 0;
    Check(whole == COUNTED, std::format("{}: {} of {} frames have the materials, the torch, the paths and the cards", where, whole, COUNTED));
  }

 private:
  static constexpr uint32_t DI_FLAGS = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_NRD;
  static constexpr float EYE_HEIGHT = 5.f;
  static constexpr std::array<float, 2> MIDDLE = {WIDTH * PIXEL / 2.f, HEIGHT * PIXEL / 2.f};

  static void Until(const char* what, const auto& done) {
    for (const ULONGLONG until = GetTickCount64() + START_MS; !done(); Sleep(20)) {
      if (bridge_api::bridge.failed) End(bridge_api::bridge.status);
      if (GetTickCount64() > until) End(std::format("{}: not in {} s", what, START_MS / 1000));
    }
  }
  // With the guides for NRD and FSR as the upscaler: beside DLSS the helper opens Ray Reconstruction with them, and in that opening the layer lists every
  // living object of the process ("Live ID3D12...", #255 and more).
  bool Prepare() const {
    return bridge_api::Prepare(host_.device.Get(), size_[0], size_[1], true, true, DXGI_FORMAT_UNKNOWN, true, bridge_api::UPSCALER_FSR, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.environment = true, .specular_f0 = true, .torch_di = true, .geo_normal = true});
  }
  template <typename T>
  void FillWith(const bridge_api::Texture& target, const T& texel) const {
    if (!target.texture) End("a texture of the set is missing");
    D3D11_TEXTURE2D_DESC desc = {};
    target.texture->GetDesc(&desc);
    host_.context->UpdateSubresource(target.texture.Get(), 0, nullptr, std::vector<T>(size_t{desc.Width} * desc.Height, texel).data(), desc.Width * sizeof(T), 0);
  }
  // The same ground under the same camera as in Host::Create, with a G-buffer: grey, half smooth, straight up.
  void Fill() const {
    const auto& bridge = bridge_api::bridge;
    const auto [width, height] = size_;
    const float pixel = WIDTH * PIXEL / static_cast<float>(width);
    std::vector<std::array<float, 4>> positions(size_t{width} * height);
    for (uint32_t y = 0; y < height; ++y) {
      for (uint32_t x = 0; x < width; ++x) positions[(size_t{y} * width) + x] = {(static_cast<float>(x) + 0.5f) * pixel, 0.f, (static_cast<float>(y) + 0.5f) * pixel, EYE_HEIGHT};
    }
    host_.context->UpdateSubresource(bridge.rt_positions.texture.Get(), 0, nullptr, positions.data(), width * 16, 0);
    const std::array<std::array<float, 4>, 2> sun = {{{0.48f, 0.8f, 0.36f, 1.f}, {MIDDLE[0], EYE_HEIGHT, MIDDLE[1], 1.f}}};
    constexpr D3D11_BOX SUN_BOX = {0, 0, 0, 2, 1, 1};
    host_.context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &SUN_BOX, sun.data(), 32, 0);

    std::vector<std::array<float, 4>> corners;
    const auto quad = [&](float x0, float z0, float x1, float z1, float y) {
      for (const auto& [x, z] : {std::pair{x0, z0}, {x1, z0}, {x1, z1}, {x0, z0}, {x1, z1}, {x0, z1}}) corners.push_back({x, y, z, 1.f});
    };
    quad(-50.f, -50.f, 50.f, 50.f, 0.f);
    quad(MIDDLE[0] - 1.f, MIDDLE[1] - 0.6f, MIDDLE[0] + 1.f, MIDDLE[1] + 0.6f, 1.5f);
    corners.insert(corners.end(), {{1.f, 0.f, 0.f, MIDDLE[0] + 3.3f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, MIDDLE[1] + 2.475f}, {0.f, 0.f, 0.f, 0.f}});
    if (corners.size() != WATER_CORNERS) End("the scene's corners");
    quad(0.f, 0.f, MIDDLE[0] - 1.2f, MIDDLE[1] * 2.f, 1.f);  // over the picture's left third: the paths from the ground meet it
    const D3D11_BOX corner_box = {0, 0, 0, static_cast<UINT>(corners.size()), 1, 1};
    host_.context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), bridge_api::RT_TRANSFER_WIDTH * 16, 0);

    constexpr uint32_t GREY = 0x3A0u | (0x3A0u << 11u) | (0x1D0u << 22u);       // about 0.5 in R11G11B10_FLOAT
    FillWith(bridge.diffuse_albedo, GREY);
    FillWith(bridge.specular_albedo, GREY);
    FillWith(bridge.normals, std::array<uint16_t, 4>{0, 0x3C00, 0, 0x3800});    // (0, 1, 0), roughness 0.5
    FillWith(bridge.roughness, uint8_t{128});
    FillWith(bridge.specular_f0, 0x80808080u);
    FillWith(bridge.rt_geo_normal, 0xFFFE7FFFu);                                // up, as rt_positions.cs_5_0.hlsl packs it
    FillWith(bridge.rt_light_surface, std::array<uint32_t, 4>{0x8080FF80u, 0x80808080u, 0x00404040u, 1u});  // rt_light_surface.cs_5_0.hlsl: up, grey, some shine
  }

  Host& host_;
  std::array<UINT, 2> size_ = {};
  ULONGLONG first_ = 0;  // when the first frame was through
  std::array<ComPtr<ID3D11Buffer>, 4> buffers_;
  std::array<bridge_api::RtMaterial, 2> records_ = {{{.form = MATERIAL_KIND_FLOOR, .textures = {MATERIAL_TEXTURE_NUMBER}}, {.form = MATERIAL_KIND_WATER | MATERIAL_WATER_SEA}}};
  static_assert(FLOOR_MATERIAL == 0 && WATER_MATERIAL == 1);
  std::array<std::array<uint8_t, bridge_api::RT_CONSTANT_ROW_BYTES>, 1> no_places_ = {};
  // The water's, and once more as a placed draw's, which every frame of the game has: without one the helper's pass for them has no thread (#1254).
  std::array<bridge_api::RtSurface, 1> surfaces_ = {{{.material = WATER_MATERIAL, .layout = WATER_LAYOUT, .instance_corners = 6}}};
  std::array<bridge_api::RtCapture, 2> captures_ = {
      {{.key = 11, .first_vertex = 0, .vertex_count = CARD_ROWS, .flags = bridge_api::RT_DYNAMIC},
       {.key = 12, .first_vertex = WATER_CORNERS, .vertex_count = 6, .flags = bridge_api::RT_DYNAMIC | bridge_api::RT_WATER}}};
  std::array<uint32_t, 2> capture_surfaces_ = {0, bridge_api::RT_SURFACES + 1};
  std::array<uint32_t, 2> capture_values_ = {bridge_api::RT_NO_CORNERS, bridge_api::RT_NO_CORNERS};
  bridge_api::MaterialRequest materials_;
  // A torch 1 m over the ground beside the plate.
  std::array<bridge_api::RtLight, 1> torches_ = {{{.place = {MIDDLE[0] + 1.6f, 1.f, MIDDLE[1]}, .reach = 8.f, .colour = {8.f, 5.f, 2.f}, .kind = bridge_api::RT_LIGHT_LINEAR}}};
  std::array<std::array<float, 4>, 1> torch_places_ = {{{MIDDLE[0] + 1.6f, 1.f, MIDDLE[1], 8.f}}};
  std::array<std::array<float, 4>, 1> torch_colours_ = {{{8.f, 5.f, 2.f, 1.f}}};
  std::array<uint8_t, 1> torch_kinds_ = {bridge_api::RT_LIGHT_LINEAR};
};

// Whether the trees were baked at the start: what the planted fault needs.
bool PlayAllParts(Host* host) {
  static AllParts parts(host);  // never taken down, as the host
  parts.Open(SET_SIZES[0]);
  uint32_t whole = 0;
  const bool runs = parts.FramesUntil(false, [&] {
    whole = (parts.Frame(KEPT_FRAMES, false) ? whole + 1 : 0);
    return whole == COUNTED;
  });
  Check(runs, std::format("{} frames in a row with the materials, the torch and the paths, before any tree", COUNTED));
  host->OpenBlock();
  const auto stand = [&] { return host->BothAre(trees::STATE_BAKED); };
  const bool baked = parts.FramesUntil(false, stand);
  Check(baked, std::format("both trees are baked in such frames (states {}, {})", host->State(0), host->State(1)));
  if (!runs || !baked) return false;
  parts.Counted("the first battle");
  parts.Open(SET_SIZES[1]);
  Check(parts.FramesUntil(true, stand), "both trees are baked at another size");
  parts.Counted("another size");
  parts.Frame(1, false);
  Check(host->BothAre(trees::STATE_NONE), std::format("the next battle: no tree is baked behind its first request ({}, {})", host->State(0), host->State(1)));
  Check(parts.FramesUntil(false, stand), "both are baked again");
  parts.Counted("the second battle");
  return true;
}

void JudgeAllParts(const std::vector<std::string>& log) {
  const auto has = [&log](std::string_view words) { return std::ranges::any_of(log, [words](const std::string& line) { return line.find(words) != std::string::npos; }); };
  Check(has("Hit materials: made for"), "the hits' materials are made");
  Check(has(": torches + paths"), "NVIDIA's pair cleans the torches and the paths");
  for (const std::string& line : log) {
    if (line.find("NRD pair") != std::string::npos || line.find("Hit materials") != std::string::npos || line.find("refused") != std::string::npos) std::printf("  %s\n", line.c_str());
  }
}

#endif  // TEST_TW_TREE_CARDS_ALL_PARTS_HPP_
