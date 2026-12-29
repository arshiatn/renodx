// Water Caustics through the game's own waves (water_light.hpp, water_effects.hpp PatchWaveMap / PatchWaterLight, water_light*.hlsl) on the
// graphics card at 3840 x 2160, the hooks' own function (DrawWaves) with the game's battle water shaders as its device gets them, every patch of
// the add-on in them and the drawn surface's targets bound (made_waters.hpp, its bar M0). Bars, written before the first run:
// W1 the map of the waves, all 10 battle waters: >= 99.9 % of the texels within 0.0045 of the normal the uncut shader itself writes to the
//    G-buffer from the same place (0.004 + its 16-bit colour); the water's height within 1 mm.
// W2 the patched shader, 10 waters, the refraction whole and half as large: with a picture X on the bed it draws what the game's own shader
//    draws over the refraction x (1 + X): >= 99.9 % of the pixels within 0.3 %. With nothing laid >= 99.9 % have the bits of one of two drawings of the
//    game's own shader (up to 0.15 % of the pixels differ between those two on this card, now and then). Arm: X two texels to the side.
//    "The game's own shader" here has the add-on's other patches in it; W2b: they leave the picture of the game's file, >= 99.9 % within 0.3 %,
//    and so does the tile's patch (PatchWaterCaustics, what a player's game has while water_light::SHOWN is off) with no tile bound. Arm: the
//    render scale's constants of 50 % at a whole picture.
// W3 everything the draw had bound is bound after it; the objects freed (the row at 0) are held by nothing; no water in any map: nothing laid.
// W4 the bed picture with the rays' sun shadow, the game's shadow map, the game's MSAA, one slice a draw: exactly 0 in full shadow, else the
//    plain picture (no sky: all of a bed's light is the sun's, in half shade too), >= 99.9 % of the pixels within 0.004. Four maps refused: a
//    river strip's light from three.
// S5 half shade under a sky k = 0.25: the bed the game has shaded, sun x V + k, times 1 + what is laid, against sun x V x caustics + k, for V 1,
//    0.75, 0.5, 0.25 and 0: >= 99.9 % of the pixels within 0.4 %. Planted fault 10, V left out of the divisor, must be red.
// W5 the bed picture by the listed footprints alone against that by all of them, both from the same maps of the waves, in seven views, with 1 for
//    each footprint's light, whole numbers that add up exactly: the same bits in every pixel, all of them twice too. Arms, must differ there: the
//    shallower slice's tiles not marked (more than 100,000 pixels of a view); the marks' reach without the mips' texels (a pixel at least: it shows
//    at the rim of what the view sees alone, elsewhere the next pixel marks the tile).
//    With their own light only a report of the pixels over 2 half-float steps. It was the first bar and a wrong one: the picture holds light - 1 in
//    16 bits, so where the light is under 0.25 one code of it is 4 to 16 steps of the light; and the list's order is not fixed, so the half-float
//    sums round another way each time (all footprints drawn twice are over it as often).
// W6 the maps are the last frame's, the eye and the bed this one's. The eye 5 m on: its bed has the light it has when the eye stands there (the maps
//    stand on whole cells of the world), off on the mean by less than a quarter of what the maps moved with the eye are (arm). The eye 300 m on:
//    nothing laid, and light again the frame after.
// The rest is written into <out> for judge.py (its bars stand there): slices over still, leaning and recorded waves, a sine, half the map
// without water, planted faults, a bed over all levels, and a recorded river (the game's camera, depth and normals) against exact light.
// NVIDIA room: none (looked at NV-SDK rooms' table: no room has water or a game's cascaded sun map); own rooms, for our wiring and Attila's data.
// tests.exe <src\games\twattila> <the game's .cso folder> <river_normal.dds> <the recorded river's folder, "-": none> <out> [time]
#include "test/tw_particle_history/mock_reshade.hpp"  // first: scene.hpp has a `device` of its own, the mock means ReShade's

#include "./scene.hpp"

#include "./made_waters.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Water light test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {

constexpr UINT POINTS = light::internal::POINTS;
constexpr UINT TEXELS = light::internal::TEXELS;
constexpr UINT SLICES = light::internal::SLICES;

ComPtr<ID3D11ComputeShader> all_read;  // in place of the marks: every tile of every slice is read, so every footprint is drawn

// The add-on's work before one water draw of a new frame (`same`: of this one still).
ID3D11ShaderResourceView* Draw(uint32_t hash, ID3D11ShaderResourceView* occlusion = nullptr, bool same = false) {
  auto& runtime = aa::internal::runtime;
  // A device's first frame only notes which waters it holds.
  for (int notes = ((light::internal::runtime.objects.level_count == 0 && !same) ? 1 : 0); notes >= 0; --notes) {
    if (!same) ++runtime.frame;
    runtime.uploads = {{.buffer = scene.camera_constants.Get(), .held = scene.camera_constants, .frame = runtime.frame, .camera = scene.seen}};
    if (notes > 0) light::DrawWaves(context.Get(), Bind(hash), QUAD, occlusion);
  }
  return light::DrawWaves(context.Get(), Bind(hash), QUAD, occlusion);
}

// Two frames of one water: the second lays the first's light. Its slices and maps into files named `name`; judge.py's truth needs the corners.
void Case(const std::string& name, uint32_t hash, int levels = 1, std::vector<UINT> slices = {0, 1, 2, 3, 4, 5, 6, 7}) {
  light::internal::runtime.levels = {};
  Draw(hash);
  light::internal::runtime.objects.marks = all_read;
  const auto drawn = light::internal::runtime.levels;
  const auto* bed = Draw(hash);
  Bar(bed != nullptr, std::format("{}: the second frame has light on its bed", name));
  auto& objects = light::internal::runtime.objects;
  std::vector<double> places;
  for (int level = 0; level < levels; ++level) {
    places.insert(places.end(), {drawn[level].side, drawn[level].corner[0], drawn[level].corner[1]});
    std::vector<uint16_t> all;
    for (const UINT slice : slices) std::ranges::copy(Read<uint16_t>(objects.light.Get(), (level * SLICES) + slice), std::back_inserter(all));
    Save(std::format("{}_light{}.bin", name, level), all);
    Save(std::format("{}_waves{}.bin", name, level), Read<Half4>(objects.waves.Get(), level));
    Save(std::format("{}_bends{}.bin", name, level), Read<Half4>(objects.bends.Get(), level));
  }
  Save(name + "_places.bin", places);
}

// W1.
void MapTests() {
  // From straight above, over the middle of the 30 m map: the same rows for both (the shaders' own eye 200 m up: nothing mirrored folds).
  for (const auto& shader : WATERS) {
    if (shader.hash == OWN) continue;
    const auto code = water::wave_map_shaders[shader.hash];
    if (code.empty()) {
      Bar(false, std::format("W1 {:08X}: no map shader", shader.hash));
      continue;
    }
    light::internal::runtime = {};
    Draw(shader.hash);
    const auto& objects = light::internal::runtime.objects;
    const auto level = light::internal::runtime.levels[0];
    const auto map = Read<Half4>(objects.waves.Get(), 0);
    const auto heights = Read<float>(objects.heights.Get(), 0);
    // The uncut shader with the same map's camera.
    Bind(shader.hash);
    context->VSSetConstantBuffers(0, 1, objects.cameras[0].GetAddressOf());
    ComPtr<ID3D11Texture2D> written = Texture(POINTS, POINTS, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    std::array<ComPtr<ID3D11RenderTargetView>, 4> targets;
    Must(device->CreateRenderTargetView(written.Get(), nullptr, targets[0].GetAddressOf()), "a target");
    for (size_t index = 1; index < 4; ++index) {
      Must(device->CreateRenderTargetView(Texture(POINTS, POINTS, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET).Get(), nullptr, targets[index].GetAddressOf()), "a target");
    }
    const std::array<ID3D11RenderTargetView*, 4> bound = {targets[0].Get(), targets[1].Get(), targets[2].Get(), targets[3].Get()};
    context->OMSetRenderTargets(4, bound.data(), nullptr);
    constexpr D3D11_VIEWPORT MAP = {.Width = POINTS, .Height = POINTS, .MaxDepth = 1.f};
    context->RSSetViewports(1, &MAP);
    context->Draw(6, 0);
    const auto truth = Read<std::array<float, 4>>(ViewOf(written.Get()).Get());
    size_t right = 0;
    size_t level_right = 0;
    double largest_slope = 0.;
    for (size_t index = 0; index < map.size(); ++index) {
      const double x = Half(map[index][0]);
      const double z = Half(map[index][2]);
      // The G-buffer's normal is one over its longest component.
      const std::array<double, 3> written_normal = {(truth[index][0] * 2.) - 1., (truth[index][1] * 2.) - 1., (truth[index][2] * 2.) - 1.};
      const double length = std::hypot(written_normal[0], written_normal[1], written_normal[2]);
      right += (Half(map[index][3]) == 1.f && std::abs(x - (written_normal[0] / length)) <= 0.0045 && std::abs(z - (written_normal[2] / length)) <= 0.0045) ? 1 : 0;
      largest_slope = std::max(largest_slope, std::hypot(x, z));
      level_right += (std::abs(((heights[index] - 0.5) * light::internal::HEIGHTS) + level.eye_height - 2.642) <= 1e-3) ? 1 : 0;
    }
    const double share = 100. * static_cast<double>(right) / static_cast<double>(map.size());
    Bar(share >= 99.9 && level_right == map.size() && largest_slope > 0.02,
        std::format("W1 {:08X}: {:.3f} % of the map's normals are the game's own, {} of {} heights, slopes up to {:.2f}", shader.hash, share, level_right, map.size(), largest_slope));
  }
}

// W2.
void ShaderTests(const fs::path& game_shaders) {
  scene.SetSun(45., 40.);
  for (const UINT divided : {1u, 2u}) {
    const std::array<UINT, 2> size = {W / divided, H / divided};
    // On the bed: a ramp of its own for each colour, 0 to 1 over 64 texels and back.
    std::vector<std::array<float, 4>> laid(size_t{size[0]} * size[1]);
    auto lit = laid;
    auto aside = laid;
    const auto wave = [](double at) { return static_cast<float>(1. - std::abs((std::fmod(at + 6400., 128.) / 64.) - 1.)); };
    const auto of = [&](double x, double y) { return std::array<float, 4>{wave(x), wave(y), wave((x + y) * 0.7), 0.f}; };
    constexpr std::array<float, 4> BED = {0.8f, 0.6f, 0.4f, 1.f};
    for (UINT y = 0; y < size[1]; ++y) {
      for (UINT x = 0; x < size[0]; ++x) {
        const size_t at = (size_t{y} * size[0]) + x;
        laid[at] = of(x, y);
        aside[at] = of(x + 2., y);
        for (int colour = 0; colour < 3; ++colour) lit[at][colour] = BED[colour] * (1.f + laid[at][colour]);
        lit[at][3] = BED[3];
      }
    }
    const auto view = [&](const auto& texels) {
      return ViewOf(Texture(size[0], size[1], DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), size[0] * 16).Get());
    };
    const std::vector<std::array<float, 4>> plain(laid.size(), BED);
    const auto plain_view = view(plain);
    const auto lit_view = view(lit);
    const auto laid_view = view(laid);
    const auto aside_view = view(aside);
    constexpr std::array<float, 4> HALF = {0.5f, 0.5f, 0.5f, 0.5f};
    const auto half_scale = Constants(HALF.data(), sizeof(HALF));
    const auto target = Texture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    std::array<ComPtr<ID3D11RenderTargetView>, 4> targets;
    for (size_t index = 0; index < 4; ++index) {
      const auto texture = (index == 3 ? target : Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET));
      Must(device->CreateRenderTargetView(texture.Get(), nullptr, targets[index].GetAddressOf()), "a target");
    }
    const auto target_view = ViewOf(target.Get());
    for (const auto& shader : WATERS) {
      if (shader.hash == OWN) continue;
      const auto game = CreateWater(MadeWater(game_shaders, shader.hash, WATER_STEP).code);
      const auto& with_light = scene.pixels[shader.hash];
      const auto draw = [&](ID3D11PixelShader* pixel, const ComPtr<ID3D11ShaderResourceView>& refraction, const ComPtr<ID3D11ShaderResourceView>& bed,
                            ID3D11Buffer* render_scale = nullptr) {
        scene.refraction = refraction;
        Bind(shader.hash);
        const std::array<ID3D11RenderTargetView*, 4> bound = {targets[0].Get(), targets[1].Get(), targets[2].Get(), targets[3].Get()};
        context->OMSetRenderTargets(4, bound.data(), nullptr);
        scene.bind_more(context.Get());
        if (render_scale != nullptr) context->PSSetConstantBuffers(twattila::view_share::internal::SLOT, 1, &render_scale);
        constexpr std::array<FLOAT, 4> NONE = {-1.f, -1.f, -1.f, -1.f};
        context->ClearRenderTargetView(targets[3].Get(), NONE.data());
        context->PSSetShader(pixel, nullptr, 0);
        context->PSSetShaderResources(water::WATER_CAUSTICS_SLOT, 1, bed.GetAddressOf());
        context->Draw(6, 0);
        return Read<std::array<float, 4>>(target_view.Get());
      };
      const auto truth = draw(game.Get(), lit_view, nullptr);
      const auto dark = draw(game.Get(), plain_view, nullptr);
      const auto ours = draw(with_light.Get(), plain_view, laid_view);
      const auto off = draw(with_light.Get(), plain_view, nullptr);
      const auto again = draw(game.Get(), plain_view, nullptr);
      const auto arm = draw(with_light.Get(), plain_view, aside_view);
      const auto file = draw(CreateWater(GameCode(game_shaders, shader.hash)).Get(), lit_view, nullptr);
      const auto tile = draw(CreateWater(water::PatchWaterCaustics(MadeWater(game_shaders, shader.hash, WATER_STEP | SURFACE_STEP).code, shader)).Get(), lit_view, nullptr);
      const auto scaled = draw(game.Get(), lit_view, nullptr, half_scale.Get());
      size_t drawn = 0, right = 0, same = 0, arm_right = 0, seen = 0, itself = 0, as_file = 0, as_tile = 0, as_scaled = 0;
      for (size_t at = 0; at < truth.size(); ++at) {
        if (truth[at][0] == -1.f || !std::isfinite(truth[at][0])) continue;
        ++drawn;
        const auto near_to = [&](const auto& picture) {
          bool all = true;
          for (int colour = 0; colour < 3; ++colour) all = all && std::abs(picture[at][colour] - truth[at][colour]) <= 0.003f * std::abs(truth[at][colour]) + 1e-6f;
          return all;
        };
        right += near_to(ours) ? 1 : 0;
        arm_right += near_to(arm) ? 1 : 0;
        seen += near_to(dark) ? 0 : 1;
        as_file += near_to(file) ? 1 : 0;
        as_tile += near_to(tile) ? 1 : 0;
        as_scaled += near_to(scaled) ? 1 : 0;
        same += (off[at] == dark[at] || off[at] == again[at]) ? 1 : 0;
        itself += (again[at] == dark[at]) ? 1 : 0;
      }
      const double count = static_cast<double>(std::max<size_t>(drawn, 1));
      Bar(drawn > 1000000 && as_file >= 0.999 * count && as_tile >= 0.999 * count,
          std::format("W2b {:08X}, refraction 1 / {}: the add-on's other patches leave {:.3f} % of the pixels as the game's file draws them, the tile's with none bound {:.3f} %", shader.hash, divided,
                      100. * as_file / count, 100. * as_tile / count));
      Bar(as_scaled < 0.999 * count, std::format("W2b {:08X}, refraction 1 / {} planted fault, a render scale of 50 % told at a whole picture, must be red: {:.3f} %", shader.hash, divided, 100. * as_scaled / count));
      Bar(drawn > 1000000 && right >= 0.999 * count && same >= 0.999 * count && seen >= 0.5 * count && arm_right <= 0.5 * count,
          std::format("W2 {:08X}, refraction 1 / {}: {:.3f} % of {} pixels as the game's shader over the lit bed; nothing laid: {:.3f} % the bits of one of two drawings of the game's (those two alike: {:.3f} %); the light shows in {:.0f} %; "
                      "arm two texels aside: {:.1f} % right (must be under 50)", shader.hash, divided, 100. * right / count, drawn, 100. * same / count, 100. * itself / count, 100. * seen / count, 100. * arm_right / count));
    }
  }
}

// W3: every stage the passes touch, by what Get returns.
std::vector<const void*> Bound() {
  std::vector<const void*> all;
  const auto keep = [&](auto* object) {
    all.push_back(object);
    if (object != nullptr) object->Release();
  };
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  context->OMGetRenderTargets(8, targets.data(), &depth);
  for (auto* target : targets) keep(target);
  keep(depth);
  std::array<FLOAT, 4> factor = {};
  UINT mask = 0, reference = 0, count = 16;
  ID3D11BlendState* blend = nullptr;
  context->OMGetBlendState(&blend, factor.data(), &mask);
  keep(blend);
  ID3D11DepthStencilState* depth_state = nullptr;
  context->OMGetDepthStencilState(&depth_state, &reference);
  keep(depth_state);
  ID3D11RasterizerState* rasterizer = nullptr;
  context->RSGetState(&rasterizer);
  keep(rasterizer);
  std::array<D3D11_VIEWPORT, 16> viewports = {};
  context->RSGetViewports(&count, viewports.data());
  for (const auto value : {mask, reference, count, std::bit_cast<uint32_t>(viewports[0].Width), std::bit_cast<uint32_t>(viewports[0].Height), std::bit_cast<uint32_t>(factor[1])}) {
    all.push_back(reinterpret_cast<const void*>(uintptr_t{value}));
  }
  ID3D11VertexShader* vertex = nullptr;
  context->VSGetShader(&vertex, nullptr, nullptr);
  keep(vertex);
  ID3D11GeometryShader* geometry = nullptr;
  context->GSGetShader(&geometry, nullptr, nullptr);
  keep(geometry);
  ID3D11PixelShader* pixel = nullptr;
  context->PSGetShader(&pixel, nullptr, nullptr);
  keep(pixel);
  ID3D11ComputeShader* compute = nullptr;
  context->CSGetShader(&compute, nullptr, nullptr);
  keep(compute);
  ID3D11InputLayout* layout = nullptr;
  context->IAGetInputLayout(&layout);
  keep(layout);
  D3D11_PRIMITIVE_TOPOLOGY topology = {};
  context->IAGetPrimitiveTopology(&topology);
  all.push_back(reinterpret_cast<const void*>(uintptr_t{static_cast<uint32_t>(topology)}));
  for (UINT slot = 0; slot < 14; ++slot) {
    std::array<ID3D11Buffer*, 3> buffers = {};
    context->VSGetConstantBuffers(slot, 1, buffers.data());
    context->PSGetConstantBuffers(slot, 1, &buffers[1]);
    context->CSGetConstantBuffers(slot, 1, &buffers[2]);
    for (auto* buffer : buffers) keep(buffer);
  }
  for (UINT slot = 0; slot < 60; ++slot) {
    std::array<ID3D11ShaderResourceView*, 3> views = {};
    context->VSGetShaderResources(slot, 1, views.data());
    context->PSGetShaderResources(slot, 1, &views[1]);
    context->CSGetShaderResources(slot, 1, &views[2]);
    for (auto* view : views) keep(view);
  }
  for (UINT slot = 0; slot < 8; ++slot) {
    std::array<ID3D11SamplerState*, 2> samplers = {};
    ID3D11UnorderedAccessView* uav = nullptr;
    context->PSGetSamplers(slot, 1, samplers.data());
    context->CSGetSamplers(slot, 1, &samplers[1]);
    context->CSGetUnorderedAccessViews(slot, 1, &uav);
    for (auto* sampler : samplers) keep(sampler);
    keep(uav);
  }
  return all;
}

void StateTests() {
  // Something of the "game's" in every compute slot, at the vertex shader's t0, a geometry shader's place empty, a blend and a depth state.
  std::vector<ComPtr<ID3D11UnorderedAccessView>> storage(8);
  for (auto& view : storage) Must(device->CreateUnorderedAccessView(Texture(1, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS).Get(), nullptr, view.GetAddressOf()), "a storage view");
  ComPtr<ID3D11ComputeShader> compute;
  Must(device->CreateComputeShader(__water_light_bend.data(), __water_light_bend.size(), nullptr, compute.GetAddressOf()), "a compute shader");
  constexpr D3D11_DEPTH_STENCIL_DESC GAME_DEPTH = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  constexpr D3D11_RASTERIZER_DESC GAME_RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_FRONT, .DepthClipEnable = TRUE};
  constexpr D3D11_BLEND_DESC GAME_BLEND = {.IndependentBlendEnable = TRUE};
  ComPtr<ID3D11DepthStencilState> depth_state;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11BlendState> blend;
  Must(device->CreateDepthStencilState(&GAME_DEPTH, depth_state.GetAddressOf()), "a state");
  Must(device->CreateRasterizerState(&GAME_RASTERIZER, rasterizer.GetAddressOf()), "a state");
  Must(device->CreateBlendState(&GAME_BLEND, blend.GetAddressOf()), "a state");
  const auto depth = Texture(W, H, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL);
  ComPtr<ID3D11DepthStencilView> depth_view;
  Must(device->CreateDepthStencilView(depth.Get(), nullptr, depth_view.GetAddressOf()), "a depth view");
  constexpr std::array<FLOAT, 4> FACTOR = {0.25f, 0.5f, 0.75f, 1.f};
  light::internal::runtime = {};
  size_t apart = 0;
  for (int draw = 0; draw < 5; ++draw) {
    auto& runtime = aa::internal::runtime;
    if (draw != 4) ++runtime.frame;  // the last one: a frame's second draw
    runtime.uploads = {{.buffer = scene.camera_constants.Get(), .held = scene.camera_constants, .frame = runtime.frame, .camera = scene.seen}};
    const auto& shader = Bind(PLANE);
    std::array<ID3D11RenderTargetView*, 4> targets;
    std::ranges::transform(scene.targets, targets.begin(), [](const auto& target) { return target.Get(); });
    context->OMSetRenderTargets(4, targets.data(), depth_view.Get());
    scene.bind_more(context.Get());
    context->OMSetDepthStencilState(depth_state.Get(), 7);
    context->RSSetState(rasterizer.Get());
    context->OMSetBlendState(blend.Get(), FACTOR.data(), 0xFFFF);
    for (UINT slot = 0; slot < 2; ++slot) context->VSSetShaderResources(slot, 1, scene.white.GetAddressOf());
    context->CSSetShader(compute.Get(), nullptr, 0);
    for (UINT slot = 0; slot < 8; ++slot) {
      context->CSSetShaderResources(slot, 1, scene.white.GetAddressOf());
      context->CSSetUnorderedAccessViews(slot, 1, storage[slot].GetAddressOf(), nullptr);
      context->CSSetConstantBuffers(slot, 1, scene.shadow_constants.GetAddressOf());
      context->CSSetSamplers(slot, 1, scene.wrap.GetAddressOf());
    }
    const auto before = Bound();
    light::DrawWaves(context.Get(), shader, QUAD, nullptr);
    const auto after = Bound();
    for (size_t at = 0; at < before.size(); ++at) apart += (before[at] != after[at]) ? 1 : 0;
  }
  Bar(apart == 0, std::format("W3 the game's bindings: {} apart after five draws (a first frame that only notes, one that makes, two with light, a frame's second)", apart));
  scene.SetWater(scene.seen.position[0] + 300., scene.seen.position[2], 2.642, 100., 100.);
  Draw(PLANE);
  auto* bed = Draw(PLANE);
  const auto laid = Read<Half4>(bed);
  Bar(std::ranges::all_of(laid, [](const Half4& texel) { return Half(texel[0]) == 0.f && Half(texel[1]) == 0.f && Half(texel[2]) == 0.f; }), "W3 no water in any map: nothing laid");
  context->ClearState();
  context->Flush();
  auto* held = light::internal::runtime.objects.light.Get();
  held->AddRef();
  light::internal::runtime = {};
  Bar(held->Release() == 0, "W3 the freed objects are held by nothing");
}

// W4: the bed picture once more with one thing handed over another way. In full shadow it is exactly 0; elsewhere the plain picture's light,
// 99.9 % of the pixels within 0.004 (the waves drawn twice differ in a few texels on this card: W2).
void BedTests() {
  light::internal::runtime = {};
  SetNormal(-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]);
  Draw(PLANE);
  const auto plain = Read<Half4>(Draw(PLANE));
  constexpr UINT WIDE = W / 2;  // the refraction's, so the bed picture's
  size_t lit = 0;
  for (const auto& texel : plain) lit += (std::abs(Half(texel[0])) > 0.02f) ? 1 : 0;
  // `shadow`: a bed pixel's column to 0 in full shadow, 1 elsewhere; negative: not judged.
  const auto judge = [&](const char* name, ID3D11ShaderResourceView* bed, auto shadow) {
    if (bed == nullptr) {
      Bar(false, std::format("W4 {}: nothing on the bed", name));
      return;
    }
    const auto picture = Read<Half4>(bed);
    size_t wrong = 0;
    size_t judged = 0;
    size_t dark_wrong = 0;
    for (size_t at = 0; at < picture.size(); ++at) {
      const float keeps = shadow(static_cast<UINT>(at % WIDE));
      if (keeps < 0.f) continue;
      ++judged;
      wrong += (std::abs(Half(picture[at][0]) - (keeps * Half(plain[at][0]))) > 0.004f) ? 1 : 0;
      dark_wrong += (keeps == 0.f && Half(picture[at][0]) != 0.f) ? 1 : 0;
    }
    Bar(1000 * wrong <= judged && dark_wrong == 0 && judged > picture.size() / 2 && lit > 100000,
        std::format("W4 {}: {} of {} pixels off (a thousandth allowed), {} lit in full shadow ({} with light)", name, wrong, judged, dark_wrong, lit));
  };
  const auto all = [](UINT) { return 1.f; };
  judge("the same frame again", Draw(PLANE), all);

  // The rays' occlusion: a third of the picture in shadow, a third half in it, a third in the sun.
  const auto third = [](UINT x) { return (x < WIDE / 3) ? 0.f : ((x < WIDE * 2 / 3) ? 0.5f : 1.f); };
  std::vector<float> occlusion(size_t{W} * H);
  for (size_t at = 0; at < occlusion.size(); ++at) occlusion[at] = 1.f - third(static_cast<UINT>(at % W) / 2);
  judge("the rays' sun shadow", Draw(PLANE, ViewOf(Texture(W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, occlusion.data(), W * 4).Get()).Get()),
        [&](UINT x) { return (third(x) > 0.f) ? 1.f : 0.f; });

  // The game's shadow map, its one cascade laid over the picture: its left half in shadow (the plane's: t4, s1, b1).
  constexpr UINT MAP = 64;
  std::array<float, MAP> depths = {};
  std::fill(depths.begin() + (MAP / 2), depths.end(), 1.f);
  const auto map = ViewOf(Texture(MAP, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depths.data(), MAP * 4).Get());
  constexpr D3D11_SAMPLER_DESC LESS = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                       .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL};
  ComPtr<ID3D11SamplerState> less;
  Must(device->CreateSamplerState(&LESS, less.GetAddressOf()), "a sampler");
  std::array<float, 45 * 4> shadow = {};
  for (int axis = 0; axis < 4; ++axis) {
    const float across = scene.seen.view_projection[axis];
    const float deep = scene.seen.view_projection[12 + axis];
    shadow[(2 * 4) + axis] = 0.5f * (across + deep);
    shadow[(3 * 4) + axis] = shadow[(4 * 4) + axis] = 0.5f * deep;
    shadow[(5 * 4) + axis] = deep;
    shadow[(37 + axis) * 4] = 1e9f;
  }
  shadow[(34 * 4) + 3] = 1.f;  // one cascade
  shadow[(41 * 4) + 2] = shadow[(41 * 4) + 3] = 1.f;
  const auto shadow_constants = Constants(shadow.data(), sizeof(shadow));
  ++aa::internal::runtime.frame;
  aa::internal::runtime.uploads = {{.buffer = scene.camera_constants.Get(), .held = scene.camera_constants, .frame = aa::internal::runtime.frame, .camera = scene.seen}};
  const auto& plane = Bind(PLANE);
  context->PSSetShaderResources(4, 1, map.GetAddressOf());
  context->PSSetSamplers(1, 1, less.GetAddressOf());
  context->PSSetConstantBuffers(1, 1, shadow_constants.GetAddressOf());
  judge("the game's shadow map", light::DrawWaves(context.Get(), plane, QUAD, nullptr),
        [](UINT x) { return (std::abs(static_cast<int>(x) - static_cast<int>(WIDE / 2)) <= static_cast<int>(WIDE / MAP)) ? -1.f : ((x < WIDE / 2) ? 0.f : 1.f); });

  // The game's MSAA: a G-buffer of four samples a pixel.
  const auto one_sample = scene.targets;
  for (size_t index = 0; index < scene.targets.size(); ++index) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = (index == 0 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8_UNORM),
                                       .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> texture;
    Must(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "a texture of four samples");
    Must(device->CreateRenderTargetView(texture.Get(), nullptr, scene.targets[index].ReleaseAndGetAddressOf()), "a target of four samples");
  }
  SetNormal(-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]);
  const auto bind_more = std::exchange(scene.bind_more, nullptr);  // the drawn surface's targets have one sample
  judge("the game's MSAA", Draw(PLANE), all);
  scene.bind_more = bind_more;
  scene.targets = one_sample;

  // A graphics card whose vertex shaders cannot choose the slice: one draw a slice.
  auto& objects = light::internal::runtime.objects;
  Must(device->CreateVertexShader(__water_light_footprint_slice.data(), __water_light_footprint_slice.size(), nullptr, objects.footprint.ReleaseAndGetAddressOf()), "the slices' shader");
  ComPtr<ID3D11Resource> slices;
  objects.light->GetResource(slices.GetAddressOf());
  for (UINT slice = 0; slice < objects.level_count * SLICES; ++slice) {
    const D3D11_RENDER_TARGET_VIEW_DESC desc = {.Format = DXGI_FORMAT_R16_FLOAT, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
                                                .Texture2DArray = {.FirstArraySlice = slice, .ArraySize = 1}};
    Must(device->CreateRenderTargetView(slices.Get(), &desc, objects.slice_target[slice / SLICES][slice % SLICES].ReleaseAndGetAddressOf()), "a slice");
  }
  objects.slices_at_once = false;
  judge("one slice a draw", Draw(PLANE), all);

  // Four maps refused by the graphics card before: a river strip has its light from three.
  light::internal::runtime = {};
  light::internal::runtime.objects = {.device = device, .refused = light::internal::MAX_LEVELS};
  light::internal::runtime.strip_frame = aa::internal::runtime.frame;
  Draw(0x2E9F5935);
  auto* strip = Draw(0x2E9F5935);
  Bar(strip != nullptr && light::internal::runtime.objects.level_count == light::internal::MAX_LEVELS - 1,
      std::format("W4 four maps refused, a river strip: {} maps, light {}", light::internal::runtime.objects.level_count, strip != nullptr ? "laid" : "MISSING"));
  light::internal::runtime = {};
}

// A shader's source, `prefix` before it and the file `include` names in it in its place, with one line changed: a planted fault.
ComPtr<ID3DBlob> Plant(const fs::path& file, const char* target, const std::string& prefix, const std::string& include, const std::string& old_text, const std::string& new_text) {
  const auto bytes = Load<char>(file);
  std::string source = prefix + std::string(bytes.begin(), bytes.end());
  const std::string line = "#include \"./" + include + "\"";
  if (const size_t at = source.find(line); at != std::string::npos) {
    const auto included = Load<char>(file.parent_path() / include);
    source.replace(at, line.size(), std::string(included.begin(), included.end()));
  }
  const size_t at = source.find(old_text);
  if (at == std::string::npos) {
    std::printf("FAIL setup: the planted fault's line is not in the shader: %s\n", old_text.c_str());
    std::exit(1);
  }
  source.replace(at, old_text.size(), new_text);
  return Compile(source, target, file.string().c_str());
}

void PlantFootprint(const fs::path& source_folder, const std::string& old_text, const std::string& new_text) {
  const auto code = Plant(source_folder / "water_light_footprint.vs_5_0.hlsl", "vs_5_0", "", "water_light_quad.hlsli", old_text, new_text);
  Must(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, light::internal::runtime.objects.footprint.ReleaseAndGetAddressOf()), "a planted shader");
}

// The bed's shader with one line changed, in the runtime's place.
void PlantBed(const fs::path& source_folder, const std::string& old_text, const std::string& new_text) {
  const auto code = Plant(source_folder / "water_light_bed.cs_5_0.hlsl", "cs_5_0", "", "", old_text, new_text);
  Must(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, light::internal::runtime.objects.bed.ReleaseAndGetAddressOf()), "a planted shader");
}

// S5.
void HalfShadeTests(const fs::path& source_folder) {
  constexpr std::array<float, 5> KEEPS = {1.f, 0.75f, 0.5f, 0.25f, 0.f};
  constexpr float SKY = 0.25f;
  const auto keeps_at = [](size_t at, UINT wide) { return KEEPS[(at % wide) * KEEPS.size() / wide]; };
  light::internal::runtime = {};
  scene.SetSun(45., 40.);
  SetNormal(-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]);
  Draw(PLANE);
  const auto plain = Read<Half4>(Draw(PLANE));
  std::vector<float> occlusion(size_t{W} * H);
  for (size_t at = 0; at < occlusion.size(); ++at) occlusion[at] = 1.f - keeps_at(at, W);
  const auto occluded = ViewOf(Texture(W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, occlusion.data(), W * 4).Get());
  scene.SetSun(45., 40., SKY);
  // The share of the pixels of each strip whose light in the end is right.
  const auto right = [&] {
    const auto laid = Read<Half4>(Draw(PLANE, occluded.Get()));
    std::array<size_t, KEEPS.size()> good = {};
    std::array<size_t, KEEPS.size()> all = {};
    for (size_t at = 0; at < laid.size(); ++at) {
      const size_t strip = (at % (W / 2)) * KEEPS.size() / (W / 2);
      if (std::abs(Half(plain[at][0])) <= 0.02f) continue;
      const float truth = (KEEPS[strip] * (1.f + Half(plain[at][0]))) + SKY;
      ++all[strip];
      good[strip] += (std::abs(((KEEPS[strip] + SKY) * (1.f + Half(laid[at][0]))) - truth) <= 0.004f * truth) ? 1 : 0;
    }
    std::array<double, KEEPS.size()> shares = {};
    for (size_t strip = 0; strip < KEEPS.size(); ++strip) shares[strip] = (all[strip] > 10000) ? (100. * static_cast<double>(good[strip]) / static_cast<double>(all[strip])) : -1.;
    return shares;
  };
  const auto ours = right();
  PlantBed(source_folder, "sun / max(sun + sky, 1e-6f)", "sun / max(lighting[1].xyz * (max(dot(normal, to_sun), 0.f) * scales.x) + sky, 1e-6f)");
  const auto fault = right();
  Bar(std::ranges::all_of(ours, [](double share) { return share >= 99.9; }),
      std::format("S5 half shade with a sky: {:.3f} / {:.3f} / {:.3f} / {:.3f} / {:.3f} % right where the sun keeps 1, .75, .5, .25, 0", ours[0], ours[1], ours[2], ours[3], ours[4]));
  Bar(fault[1] < 99.9 && fault[2] < 99.9 && fault[3] < 99.9,
      std::format("S5 planted fault 10, the shadow left out of the divisor, must be red: {:.1f} / {:.1f} / {:.1f} % right at .75, .5, .25", fault[1], fault[2], fault[3]));
  light::internal::runtime = {};
  scene.SetSun(45., 40.);
}

// The share of all footprints that the last frame's draws held, in per cent.
double Drawn() {
  auto& objects = light::internal::runtime.objects;
  constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = 16 * light::internal::MAX_LEVELS, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Must(device->CreateBuffer(&DESC, nullptr, staging.GetAddressOf()), "a staging buffer");
  context->CopyResource(staging.Get(), objects.arguments.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read");
  double vertices = 0.;
  for (UINT level = 0; level < objects.level_count; ++level) vertices += static_cast<const uint32_t*>(mapped.pData)[level * 4];
  context->Unmap(staging.Get(), 0);
  return 100. * vertices / (6. * light::internal::MOST_FOOTPRINTS * objects.level_count);
}

// W5.
void ListTests(const fs::path& source_folder) {
  const auto code = Plant(source_folder / "water_light_bed.cs_5_0.hlsl", "cs_5_0", "#define WATER_LIGHT_MARKS\n", "", "0.5f * longer + exp2(ceil(log2(shorter)) + 2.f) + 1.f", "0.5f * longer");
  ComPtr<ID3D11ComputeShader> short_reach;
  Must(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, short_reach.GetAddressOf()), "a planted shader");
  const auto one_slice_code = Plant(source_folder / "water_light_bed.cs_5_0.hlsl", "cs_5_0", "#define WATER_LIGHT_MARKS\n", "",
                                    "if (slice > 0u) marks[uint3(x, y, level * WATER_LIGHT_SLICES + slice - 1u)] = 1u;", "");
  ComPtr<ID3D11ComputeShader> one_slice;
  Must(device->CreateComputeShader(one_slice_code->GetBufferPointer(), one_slice_code->GetBufferSize(), nullptr, one_slice.GetAddressOf()), "a planted shader");
  constexpr std::array<double, 3> LOW = {0.81, -0.36, -0.47};
  constexpr std::array<double, 3> DOWN = {0.5, -0.8, 0.2};
  struct View {
    const char* name;
    uint32_t hash;
    double eye_over_water;
    std::array<double, 3> look;
    double depth;
    double fall = 0.;
    UINT divided = 1;
  };
  constexpr std::array<View, 7> VIEWS = {{
      {.name = "a lake 1.5 m deep, soldier height", .hash = PLANE, .eye_over_water = EYE[1] - SURFACE, .look = LOW, .depth = 1.5},
      {.name = "a shore down to 12 m, soldier height", .hash = PLANE, .eye_over_water = EYE[1] - SURFACE, .look = LOW, .depth = 0., .fall = 0.2},
      {.name = "40 m deep, 40 m up", .hash = PLANE, .eye_over_water = 40., .look = DOWN, .depth = 40.},
      {.name = "1.5 m deep, 150 m up", .hash = PLANE, .eye_over_water = 150., .look = DOWN, .depth = 1.5},
      {.name = "a river strip, four maps", .hash = 0x2E9F5935, .eye_over_water = EYE[1] - SURFACE, .look = LOW, .depth = 1.5},
      {.name = "the lake at a render scale of 50 %", .hash = PLANE, .eye_over_water = EYE[1] - SURFACE, .look = LOW, .depth = 1.5, .divided = 2},
      {.name = "the sea, a shore down to 12 m, soldier height", .hash = 0x2BD86A89, .eye_over_water = EYE[1] - SURFACE, .look = LOW, .depth = 0., .fall = 0.2},
  }};
  const auto one_code = Compile("float main() : SV_Target { return 1; }", "ps_5_0");
  ComPtr<ID3D11PixelShader> one_each;
  Must(device->CreatePixelShader(one_code->GetBufferPointer(), one_code->GetBufferSize(), nullptr, one_each.GetAddressOf()), "a light of 1");
  scene.SetSun(45., 40.);
  SetNormal(-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]);
  size_t arm_apart = 0;
  size_t most_apart = 0;
  for (const View& view : VIEWS) {
    LookFrom({EYE[0], SURFACE + view.eye_over_water, EYE[2]}, view.look, SURFACE - view.depth, view.fall, view.divided);
    light::internal::runtime = {};
    Draw(view.hash);
    auto& objects = light::internal::runtime.objects;
    std::array<ComPtr<ID3D11Resource>, 2> maps;
    std::array<ComPtr<ID3D11Texture2D>, 2> kept;
    objects.waves->GetResource(maps[0].GetAddressOf());
    objects.heights->GetResource(maps[1].GetAddressOf());
    for (size_t index = 0; index < maps.size(); ++index) {
      ComPtr<ID3D11Texture2D> texture;
      maps[index].As(&texture);
      D3D11_TEXTURE2D_DESC desc = {};
      texture->GetDesc(&desc);
      Must(device->CreateTexture2D(&desc, nullptr, kept[index].GetAddressOf()), "a map's copy");
      context->CopyResource(kept[index].Get(), maps[index].Get());
    }
    const auto listed = objects.marks;
    // The next frame's light from the kept maps, the tiles marked by `marks`.
    const auto lit = [&](const ComPtr<ID3D11ComputeShader>& marks) {
      objects.marks = marks;
      for (size_t index = 0; index < maps.size(); ++index) context->CopyResource(maps[index].Get(), kept[index].Get());
      return Read<Half4>(Draw(view.hash));
    };
    const auto all = lit(all_read);
    const auto all_again = lit(all_read);
    const auto ours = lit(listed);
    const double drawn = Drawn();
    // How many pixels' light is farther apart than 2 half-float steps, and the farthest.
    const auto apart = [&](const std::vector<Half4>& picture) {
      size_t wrong = 0;
      float farthest = 0.f;
      for (size_t at = 0; at < all.size(); ++at) {
        const float truth = 1.f + Half(all[at][0]);
        const float steps = std::abs(1.f + Half(picture[at][0]) - truth) / std::exp2(std::floor(std::log2(std::max(truth, 1e-4f))) - 10.f);
        farthest = std::max(farthest, steps);
        wrong += (steps > 2.f) ? 1 : 0;
      }
      return std::pair(wrong, farthest);
    };
    const auto lit_pixels = std::ranges::count_if(all, [](const Half4& texel) { return Half(texel[0]) != 0.f; });
    const auto [wrong, farthest] = apart(ours);
    const auto [again_wrong, again_farthest] = apart(all_again);
    Bar(lit_pixels > 100000 && drawn > 0.,
        std::format("W5 {}: {:.1f} % of the footprints drawn; a report: {} pixels over 2 steps from all footprints' light, the farthest {:.2f} (all footprints twice: {}, {:.2f}), {} pixels lit",
                    view.name, drawn, wrong, farthest, again_wrong, again_farthest, lit_pixels));
    objects.footprint_light = one_each;
    const auto count_all = lit(all_read);
    const auto differ = [&](const std::vector<Half4>& picture) {
      size_t pixels = 0;
      for (size_t at = 0; at < picture.size(); ++at) pixels += (picture[at] != count_all[at]) ? 1 : 0;
      return pixels;
    };
    const size_t twice = differ(lit(all_read));
    const size_t left_out = differ(lit(listed));
    const size_t arm = differ(lit(short_reach));
    arm_apart += arm;
    const size_t unmarked = differ(lit(one_slice));
    most_apart = std::max(most_apart, unmarked);
    Bar(left_out == 0 && twice == 0, std::format("W5 {}, 1 for each footprint: {} pixels without the bits of all footprints (all of them twice: {}); the short reach: {}; the shallower slice not marked: {}",
                                                 view.name, left_out, twice, arm, unmarked));
  }
  Bar(most_apart > 100000, std::format("W5 planted fault, the shallower slice's tiles not marked, must differ: {} pixels of a view", most_apart));
  Bar(arm_apart != 0, std::format("W5 planted fault, the marks' reach without the mips' texels, must differ: {} pixels", arm_apart));
  light::internal::runtime = {};
  LookFrom(EYE, LOW, SURFACE - 1.5);
}

// W6.
void MoveTests() {
  constexpr std::array<double, 3> LOW = {0.81, -0.36, -0.47};
  constexpr std::array<double, 3> STEP = {4., 0.5, -3.};
  constexpr std::array<double, 3> THERE = {EYE[0] + STEP[0], EYE[1] + STEP[1], EYE[2] + STEP[2]};
  scene.SetSun(45., 40.);
  SetNormal(-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]);
  light::internal::runtime = {};
  LookFrom(THERE, LOW, SURFACE - 1.5);
  Draw(PLANE);
  const auto standing = Read<Half4>(Draw(PLANE));
  // The mean difference from the standing eye's picture; `with_eye`: the last frame's maps moved with the eye.
  const auto step = [&](bool with_eye) {
    LookFrom(EYE, LOW, SURFACE - 1.5);
    Draw(PLANE);
    if (with_eye) {
      for (auto& level : light::internal::runtime.levels) level.corner = {level.corner[0] + STEP[0], level.corner[1] + STEP[2]};
    }
    LookFrom(THERE, LOW, SURFACE - 1.5);
    const auto picture = Read<Half4>(Draw(PLANE));
    double apart = 0.;
    size_t lit = 0;
    for (size_t at = 0; at < picture.size(); ++at) {
      if (Half(standing[at][0]) == 0.f) continue;
      apart += std::abs(Half(picture[at][0]) - Half(standing[at][0]));
      ++lit;
    }
    return apart / static_cast<double>(std::max<size_t>(lit, 1));
  };
  const double moved = step(false);
  const double arm = step(true);
  Bar(arm > 0.05 && moved < 0.25 * arm, std::format("W6 the eye 5 m on: off the standing eye's light by {:.4f} on the mean; the maps moved with the eye: {:.4f} (four times as much at least)", moved, arm));
  const auto lit_pixels = [](ID3D11ShaderResourceView* bed) {
    return bed == nullptr ? 0 : std::ranges::count_if(Read<Half4>(bed), [](const Half4& texel) { return Half(texel[0]) != 0.f; });
  };
  LookFrom({EYE[0] + 300., EYE[1], EYE[2]}, LOW, SURFACE - 1.5);
  const auto jumped = lit_pixels(Draw(PLANE));
  const auto after = lit_pixels(Draw(PLANE));
  Bar(jumped == 0 && after > 100000, std::format("W6 the eye 300 m on: {} pixels with light, the frame after {}", jumped, after));
  light::internal::runtime = {};
  LookFrom(EYE, LOW, SURFACE - 1.5);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("FAIL setup: tests.exe <src\\games\\twattila> <the game's .cso folder> <river_normal.dds> <recorded river | -> <out> [time]\n");
    return 1;
  }
  const fs::path source = argv[1];
  const fs::path game_shaders = argv[2];
  const std::string recorded = argv[4];
  const std::string mode = (argc > 6 ? argv[6] : "");
  out = argv[5];
  fs::create_directories(out);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (mode.empty() ? D3D11_CREATE_DEVICE_DEBUG : 0), &LEVEL, 1, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  water::water_shaders = WATERS;
  water::light_from_waves = true;
  water::water_caustics = 1.f;
  MakeScene(game_shaders, argv[3]);
  MakeWaters(game_shaders, source);
  const auto all_code = Compile("RWTexture2DArray<uint> marks : register(u0);"
                                "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {"
                                " if (any(id.xy >= 64)) return; for (uint slice = 0; slice < 32; ++slice) marks[uint3(id.xy, slice)] = 1; }", "cs_5_0");
  Must(device->CreateComputeShader(all_code->GetBufferPointer(), all_code->GetBufferSize(), nullptr, all_read.GetAddressOf()), "the test's marks");
  scene.refraction = ViewOf(Texture(W / 2, H / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE).Get());
  LookFrom(EYE, {0.81, -0.36, -0.47}, SURFACE - 1.5);
  scene.SetWater(EYE[0], EYE[2], SURFACE);
  scene.SetSun(45., 40.);

  if (mode == "time") {
    const auto time = [&](const char* name, uint32_t hash, int draws) {
      ComPtr<ID3D11Query> disjoint;
      std::array<ComPtr<ID3D11Query>, 2> stamps;
      constexpr D3D11_QUERY_DESC DISJOINT = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
      constexpr D3D11_QUERY_DESC STAMP = {.Query = D3D11_QUERY_TIMESTAMP};
      device->CreateQuery(&DISJOINT, disjoint.GetAddressOf());
      for (auto& stamp : stamps) device->CreateQuery(&STAMP, stamp.GetAddressOf());
      std::vector<double> gpu, cpu;
      for (int frame = 0; frame < 60; ++frame) {
        context->Begin(disjoint.Get());
        context->End(stamps[0].Get());
        LARGE_INTEGER from, to, per_second;
        QueryPerformanceCounter(&from);
        for (int draw = 0; draw < draws; ++draw) Draw(hash, nullptr, draw != 0);
        QueryPerformanceCounter(&to);
        QueryPerformanceFrequency(&per_second);
        context->End(stamps[1].Get());
        context->End(disjoint.Get());
        context->Flush();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
        std::array<uint64_t, 2> ticks = {};
        while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) == S_FALSE) Sleep(0);
        for (int end = 0; end < 2; ++end) {
          while (context->GetData(stamps[end].Get(), &ticks[end], sizeof(uint64_t), 0) == S_FALSE) Sleep(0);
        }
        if (frame < 10 || clock.Disjoint) continue;
        gpu.push_back(1000. * static_cast<double>(ticks[1] - ticks[0]) / static_cast<double>(clock.Frequency));
        cpu.push_back(1000. * static_cast<double>(to.QuadPart - from.QuadPart) / static_cast<double>(per_second.QuadPart));
      }
      std::ranges::sort(gpu);
      std::ranges::sort(cpu);
      if (!gpu.empty()) {
        std::printf("COST %s: graphics card %.3f ms (best %.3f, worst %.3f), processor %.3f ms (with the test's own binds)\n", name, gpu[gpu.size() / 2], gpu.front(), gpu.back(), cpu[cpu.size() / 2]);
      }
    };
    time("a lake, one draw, three maps", PLANE, 1);
    time("a river strip, 33 draws, four maps", 0x2E9F5935, 33);
    light::internal::runtime = {};
    Draw(PLANE);
    const auto listed = std::exchange(light::internal::runtime.objects.marks, all_read);
    time("a lake, all footprints drawn", PLANE, 1);
    light::internal::runtime.objects.marks = listed;
    PlantFootprint(source, "float2(-1.f, 1.f), 0.5f, 1.f)", "float2(-1.f, 1.f), 2.f, 1.f)");
    time("a lake, the footprints' corners worked out, none drawn", PLANE, 1);
    PlantFootprint(source, "float2(-1.f, 1.f), 0.5f, 1.f)", "float2(-1.f, 1.f), 0.5f, 1.f)");
    scene.SetWater(EYE[0] + 300., EYE[2], SURFACE, 100., 100.);
    time("no water in any map", PLANE, 1);
    return 0;
  }

  // The slices, for judge.py.
  SetNormal(0.f, 1.f, 0.f);
  for (const double sun : {10., 23.4, 60.}) {
    scene.SetSun(sun, 40.);
    scene.SetWaves({0.f, 0.f, 0.f, 0.f});
    Case(std::format("still_{}", static_cast<int>(sun)), OWN);
    scene.SetWaves({0.f, 0.1f, -0.05f, 0.f});
    Case(std::format("leaning_{}", static_cast<int>(sun)), OWN);
  }
  scene.SetSun(60., 0.);
  scene.SetWaves({1.f, 0.1f, 3.f, 0.f});
  Case("sine", OWN, 3, {3});
  for (const double sun : {10., 23.4, 45., 60.}) {
    scene.SetSun(sun, 40.);
    Case(std::format("waves_{}", static_cast<int>(sun)), PLANE, 3);
  }
  scene.SetSun(23.4, 40.);
  scene.SetWaves({0.f, 0.1f, -0.05f, 0.f});
  scene.SetWater(EYE[0] + 0.45 * 30. * 0.81 - 200., EYE[2], SURFACE, 200., 400.);
  Case("half", OWN, 1, {3});
  scene.SetWater(EYE[0], EYE[2], SURFACE);
  Draw(PLANE);
  PlantFootprint(source, "quad.area = wide * abs(thin);", "quad.area = wide * thin;");
  Case("fault_sign", PLANE, 3);
  PlantFootprint(source, "const float thin = max(abs(turned - mirrored), 1.f)", "const float thin = max(abs(turned - mirrored), 1e-3f)");
  Case("fault_thin", PLANE, 3);
  light::internal::runtime = {};

  BedTests();
  HalfShadeTests(source);
  ListTests(source);
  MoveTests();

  // A flat bed over all three maps: the picture's own light, by the distance.
  for (const double sun : {23.4, 60.}) {
    scene.SetSun(sun, 40.);
    LookFrom({EYE[0], SURFACE + 12., EYE[2]}, {0.81, -0.2, -0.47}, SURFACE - 1.5);
    const auto name = std::format("far_{}", static_cast<int>(sun));
    Case(name, PLANE, 3, {3});
    // Straight at the sun: all of the bed's light is the sun's.
    SetNormal(-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]);
    Save(name + ".bin", Read<Half4>(Draw(PLANE)));
    Save("far_rows.bin", std::vector<float>(scene.seen.view_projection.begin(), scene.seen.view_projection.end()));
  }

  light::internal::runtime = {};

  // The recorded river: its camera, the bed's depth and normals, the plane at its height; the sun its day's, and at 45 degrees.
  if (recorded != "-") {
    const auto camera = Load<float>(fs::path(recorded) / "camera.bin");
    const auto level = Load<float>(fs::path(recorded) / "level.bin");
    const auto day = Load<float>(fs::path(recorded) / "light.bin");
    std::array<float, 16> rows;
    std::copy_n(camera.begin() + 36, 16, rows.begin());
    const fs::path river = recorded;
    scene.SetCamera(rows, {camera[0], camera[1], camera[2]}, level[1]);
    scene.SetWater(camera[0], camera[2], level[0]);
    scene.bed_depth = ViewOf(Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, Load<uint32_t>(river / "bed_depth.bin").data(), W * 4).Get(),
                             DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
    const auto azimuth = std::atan2(-day[3], -day[1]) * 180. / std::numbers::pi;
    const auto elevation = std::asin(-day[2] / std::hypot(day[1], day[2], day[3])) * 180. / std::numbers::pi;
    for (const double sun : {elevation, 45.}) {
      scene.SetSun(sun, azimuth);
      Draw(PLANE);
      // Straight at the sun: all the bed's light is the sun's.
      SetNormal(-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]);
      auto* bed = Draw(PLANE);
      Save(std::format("river_{}.bin", static_cast<int>(sun)), Read<Half4>(bed));
      std::printf("the recorded river: sun %.1f degrees, light on the bed %s\n", sun, bed != nullptr ? "laid" : "MISSING");
      if (sun != 45.) {
        // A planted fault in what is handed over: the maps' eye half a metre off, as another frame's would be.
        for (auto& map : light::internal::runtime.levels) map.eye_height += 0.5;
        Save("river_fault.bin", Read<Half4>(Draw(PLANE)));
      }
    }
    // Its picture: the game's plane water in its day's light over the lit bed (prepare.py), without the row and with it.
    scene.lighting_constants = Constants(day.data(), day.size() * 4);
    std::ranges::copy(day, scene.lighting.begin());
    ComPtr<ID3D11Texture2D> bed_normal = Texture(W, H, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, Load<uint32_t>(river / "bed_normal.bin").data(), W * 4);
    const auto test_normal = scene.targets[0];
    const auto test_colour = scene.targets[3];
    const auto test_refraction = scene.refraction;
    Must(device->CreateRenderTargetView(bed_normal.Get(), nullptr, scene.targets[0].ReleaseAndGetAddressOf()), "a target");
    scene.refraction = ViewOf(Texture(W / 2, H / 2, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, Load<float>(river / "lit_bed.bin").data(), W / 2 * 16).Get());
    const auto colour = Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    ComPtr<ID3D11RenderTargetView> colour_target;
    Must(device->CreateRenderTargetView(colour.Get(), nullptr, colour_target.GetAddressOf()), "a target");
    const auto game = CreateWater(MadeWater(game_shaders, PLANE, WATER_STEP).code);
    Draw(PLANE);
    auto* laid = Draw(PLANE);
    Save("picture_laid.bin", Read<Half4>(laid));
    for (const bool on : {false, true}) {
      scene.targets[0] = test_normal;
      scene.targets[3] = colour_target;
      Bind(PLANE);
      constexpr std::array<FLOAT, 4> NONE = {-1.f, -1.f, -1.f, -1.f};
      context->ClearRenderTargetView(colour_target.Get(), NONE.data());
      if (on) {
        context->PSSetShaderResources(water::WATER_CAUSTICS_SLOT, 1, &laid);
      } else {
        context->PSSetShader(game.Get(), nullptr, 0);
      }
      context->Draw(6, 0);
      Save(on ? "picture_on.bin" : "picture_off.bin", Read<Half4>(ViewOf(colour.Get()).Get()));
    }
    scene.targets[3] = test_colour;
    scene.refraction = test_refraction;
  }

  LookFrom({EYE[0], 200., EYE[2]}, {0.5, -0.8, 0.2}, SURFACE - 1.5);
  MapTests();
  LookFrom(EYE, {0.81, -0.36, -0.47}, SURFACE - 1.5);
  StateTests();
  scene.SetWater(EYE[0], EYE[2], SURFACE);
  ShaderTests(game_shaders);

  ComPtr<ID3D11InfoQueue> messages;
  size_t errors = 0;
  if (SUCCEEDED(device.As(&messages))) {
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<std::byte> room(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(room.data());
      messages->GetMessage(index, message, &bytes);
      // The maps' shaders keep the game's other outputs, into nothing: "This is OK" (D3D11).
      if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING || message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET) continue;
      if (++errors <= 12) std::printf("  debug: %s\n", message->pDescription);
    }
  }
  Bar(messages && errors == 0, std::format("the debug layer: {} errors and warnings", errors));
  std::printf("WATER LIGHT: %s (%d), peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, tw_test::PrivateGb(true));
  return failures;
}
