// One march for GT-VBAO and the drawn Light Bounce through the add-on's own hooks (light_bounce.hpp SharesMask, ao_pass.hpp, ao_at_sun.hpp,
// rt_scene.hpp, in the order of Attila's addon.cpp), on the recorded frames at 3840 x 2160 (run.ps1 -Part one_mask): <frames.txt> <addon.cpp>
// [pictures | small | plants | alone | switch] (one part of the rows, a planted fault's: O1 to O4 and O7, O5, O6, O8 to O12 and O14, O15).
// Each bar bit for bit, twice: "shared" (RENODX_TW_ONE_MASK 2 with the Light Bounce drawn) and "alone" (3, Global Illumination off).
// O1 four frames with the in-game SSAO on and off: the sun draw reads the open share, its light is the same with both, and with the pass
//    there the pass and both blurs are left out, the AO target and the blurs' are white.
// O2 a frame after another picture (Temporal Smoothing off) has that picture's own open share, not the last one's.
// O3 behind the sun draw the slot is the game's again. A torch: NVIDIA's look a texel of 1, Game's Look the open share with a clamp sampler
//    where the pass is white, and the game's own picture with the in-game SSAO off, also in the frame it is switched off in. The reflections'
//    environment (t46): the open share, by the very view the sun draws have (none made a draw).
// O4 no texture of ours made after the second frame.
// O5 a small view at 100 % with an AO pass and blurs of its own, before or after the main view's: its picture and its blurs as without the
//    march; the main one's still white, and a torch's Game's Look still the open share.
// O6 plants: a stencil of the columns 1, 0x11, 0x21, 0x31, 0x51: the prepared planes' depths carry the sign under 0x11 and 0x51 alone, and
//    the open share is another one than with 1 everywhere. A leaf, a branch and a unit drawn through material_id.hpp's hook under Ray
//    Reconstruction at Full (no history then) get 0x10, 0x30 and 0x20.
// O7 the hooks' order: the add-on's text has them in this file's; at the AO pass the hook in rt_scene.hpp's place runs once a frame, before
//    the target is white, with a bounce hook of the rays' set and their rows off.
// O8 (alone) the open share is the shared march's, by the same rows, bit for bit, trace and resolve, whatever the Light Bounce's saved
//    radius is.
// O9 (alone) rays trace the bounce at Quarter in the same frame: both sizes stand, no texture made after the second frame, the rays' bounce
//    byte for byte that of a frame without the march.
// O10 (alone) the factor of the game's ambient light runs (t51), Global Illumination off alone.
// O11 (alone) no march before the sun draws in two frames, or one frame with a multisampled depth: today's passes from the next present on,
//    until a row changes; with the game's MSAA also after a row changed, until a frame comes without it. GT-VBAO off: its memory back.
// O12 (alone) under Ray Reconstruction at Half: the open share is that without it; at Full: another noise in each frame, and a step of 64
//    texels aside or 64 frames on finds the same value on at most 5 % more of the texels that are not all open than the next frame does (by
//    chance: a texel has 33 values).
// O13 every binding of the sun draws as before them, and not one message of the D3D11 debug layer (of a draw without the short history's target: only where a
//     march keeps none yet, planted fault unwritten).
// O14 (alone) a camera cut, Temporal Smoothing on: that frame's open share is a first frame's; without the cut it is not (CONTROL).
// O15 the march switched on in the middle of a battle (behind two frames of today's passes), and off again behind three of its own: the third
//    frame after each switch has the open share, the AO and the bounce of a battle that begins there; off, none of its textures is kept.
namespace one_mask {

namespace bounce = twattila::light_bounce;
namespace module = twattila::light_bounce::internal;
namespace marks = twattila::material_id;
namespace at_sun = twattila::ao_at_sun;

constexpr std::array<UINT, 2> WHOLE = {WIDTH, HEIGHT};
constexpr std::array<UINT, 2> SMALL = {640, 360};
constexpr std::array<uint32_t, 2> BLURS = {0xB4026AF2, 0x6203C824};  // ssao00's blur_x and blur_y
constexpr uint16_t ONE = 0x3C00;                                    // 1 in 16 bits
constexpr std::array<uint8_t, 5> COLUMNS = {0x01, 0x11, 0x21, 0x31, 0x51};
constexpr UINT COLUMN = 32;

struct Asked {
  int one_mask = 2;
  bool ambient = true;  // GT-VBAO
  bool ssao = true;     // the in-game SSAO: its pass and its blurs are there
  float strength = 1.f;
  float bounce_radius = 20.f;
  float resolution = 2.f;  // the occlusion's row: Half
  bool temporal = true;
  bool reconstructing = false;
  bool rays = false;  // they trace the bounce
};
constexpr std::array<std::pair<const char*, Asked>, 2> STATES = {{{"shared", {}}, {"alone", {.one_mask = 3, .strength = 0.f}}}};

// The game's side of a view.
struct View {
  Scene scene;
  std::array<UINT, 2> size = WHOLE;
  Texture half;    // blur_x's target
  Texture normal;  // upwards everywhere
  Texture colour;
};

struct Seen {
  size_t game_draws = 0;  // of the AO pass and its two blurs
  bool white = false;     // the pass's target and blur_y's after them
  size_t ray_hooks = 0;   // rt_scene.hpp's place in the pass's hooks
  bool ray_hook_first = true;
  ComPtr<ID3D11ShaderResourceView> open_view;  // what the sun draws' texture is read by
  std::vector<uint16_t> open;
  std::vector<std::array<uint16_t, 4>> light;
  ComPtr<ID3D11ShaderResourceView> after;    // the AO slot behind the sun draw
  ComPtr<ID3D11ShaderResourceView> ambient;  // t51 during it (asked where the game's draw runs)
};

mock::Swapchain swapchain;
ComPtr<ID3D11PixelShader> reads_ao;  // the slot's texel, clamped, into the light
ID3D11RenderTargetView* ray_hook_target = nullptr;
size_t ray_hooks = 0;
bool ray_hook_first = true;
size_t traced_by_rays = 0;

// Where rt_scene.hpp OnAmbientOcclusionDraw stands: the frame's rays start here.
constexpr auto RayHook = []<typename Context>(Context& /*command*/) -> action::CallbackResult<Context> {
  ++ray_hooks;
  if (ray_hook_target != nullptr) {
    ComPtr<ID3D11Resource> resource;
    ray_hook_target->GetResource(&resource);
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Require(SUCCEEDED(resource.As(&texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)), "the AO target's view");
    std::array<UINT, 2> size = {};
    const auto texels = Read<uint16_t>(view.Get(), &size);
    ray_hook_first = ray_hook_first && std::ranges::none_of(texels, [](uint16_t texel) { return texel == ONE; });
  }
  return {};
};

// Rays' bounce: a value a texel by its place, 0.25 to 1, all at one distance; no resolve of theirs.
bool TraceByRays(ID3D11DeviceContext* native, ID3D11Texture2D* /*prepared*/, UINT width, UINT height, UINT /*scale*/, ID3D11Texture2D* traced, bool /*kept*/, bool* held, const twattila::torch_pair::SunDraw& /*draw*/) {
  std::vector<std::array<uint16_t, 4>> texels(size_t{width} * height);
  for (size_t index = 0; index < texels.size(); ++index) {
    const auto value = static_cast<uint16_t>(0x3400u + ((index * 2654435761u) >> 21) % 0x0800u);
    texels[index] = {value, 0x3800, value, 0x4400};
  }
  native->UpdateSubresource(traced, 0, nullptr, texels.data(), width * sizeof(texels[0]), 0);
  *held = false;
  ++traced_by_rays;
  return true;
}

Recorded WithStencil(const Recorded& recorded, const std::function<uint8_t(UINT)>& of_column) {
  Recorded marked = recorded;
  for (size_t texel = 0; texel < size_t{WIDTH} * HEIGHT; ++texel) marked.depth[texel * 4 + 3] = of_column(static_cast<UINT>(texel % WIDTH));
  return marked;
}

View MakeView(const Recorded& recorded, std::array<UINT, 2> size = WHOLE) {
  View view = {.scene = MakeScene(recorded, size, size[0], size[1]), .size = size};
  view.scene.light = MakeTexture(size[0], size[1], DXGI_FORMAT_R16G16B16A16_FLOAT);
  view.half = MakeTexture(size[0] / 2, size[1] / 2, DXGI_FORMAT_R16_FLOAT);
  view.normal = MakeTexture(size[0], size[1], DXGI_FORMAT_B8G8R8A8_UNORM);
  view.colour = MakeTexture(size[0], size[1], DXGI_FORMAT_B8G8R8A8_UNORM);
  constexpr std::array<FLOAT, 4> UP = {0.5f, 1.f, 0.5f, 0.f};
  constexpr std::array<FLOAT, 4> BLACK = {0.f, 0.f, 0.f, 0.f};
  context->ClearRenderTargetView(view.normal.rtv.Get(), UP.data());
  context->ClearRenderTargetView(view.colour.rtv.Get(), BLACK.data());
  twattila::anti_aliasing::internal::display_size.store((uint64_t{WIDTH} << 32) | HEIGHT);
  return view;
}

// As a new battle: nothing of the last sequence.
void NewBattle() {
  Restart();
  auto& runtime = module::runtime;
  runtime.objects = {};
  runtime.mask = {};
  runtime.share_refusal = {};
  runtime.mask_refusal = {};
  runtime.mask_light = {};
  runtime.mask_seen_frame = UINT64_MAX;
  runtime.frame = 6000;
  marks::state = {};
}

// The add-on's present, in its order.
void NextFrame(const Asked& asked) {
  module::one_mask = asked.one_mask;
  twattila::dlaa_bridge::bridge.reconstructing = asked.reconstructing;
  bounce::SetRayTracedTrace(&TraceByRays);
  bounce::Update(&swapchain, {.strength = asked.strength, .radius = asked.bounce_radius, .thickness = 0.1f, .quality = 1.f, .directions = 0.f, .resolution = 1.f,
                              .temporal = asked.temporal ? 1.f : 0.f, .denoise = 1.f});
  core::multi_bounce_ao = asked.strength == 0.f;
  bounce::SetRayTraced(asked.rays, 2.f, false, false);
  const Rows rows = {.wanted = asked.ambient, .temporal = asked.temporal, .denoise = true, .resolution = asked.resolution, .reconstructing = asked.reconstructing};
  bounce::Share(asked.ambient, {.resolution = asked.resolution, .strength = 1.f, .radius = 12.5f, .thickness = 0.1f, .quality = 1.f, .directions = 0.f,
                                .temporal = asked.temporal ? 1.f : 0.f, .denoise = 1.f});
  Present(rows);
}

// The game's AO pass and its blurs of `view`, through their hooks.
void AmbientPasses(const View& view, Seen* seen) {
  constexpr std::array<FLOAT, 4> GAME = {0.25f, 0.25f, 0.25f, 0.25f};
  context->ClearRenderTargetView(view.scene.ao.rtv.Get(), GAME.data());
  context->ClearRenderTargetView(view.scene.blurred.rtv.Get(), GAME.data());
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(view.size[0]), .Height = static_cast<float>(view.size[1]), .MaxDepth = 1.f};
  const std::array<const Texture*, 3> targets = {&view.scene.ao, &view.half, &view.scene.blurred};
  const std::array<ID3D11ShaderResourceView*, 3> reads = {view.scene.depth_srv.Get(), view.scene.ao.srv.Get(), view.half.srv.Get()};
  const std::array<ID3D11Buffer*, 2> constants = {view.scene.camera.Get(), view.scene.ao_constants.Get()};
  ray_hook_target = view.scene.ao.rtv.Get();
  for (size_t pass = 0; pass < targets.size(); ++pass) {
    context->ClearState();
    context->RSSetViewports(1, &viewport);
    context->RSSetState(game_rasterizer.Get());
    context->OMSetRenderTargets(1, targets[pass]->rtv.GetAddressOf(), nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
    const std::array<ID3D11ShaderResourceView*, 2> views = {reads[pass], view.scene.depth_srv.Get()};
    context->PSSetShaderResources(0, 2, views.data());
    context->PSSetSamplers(0, 1, point_clamp.GetAddressOf());
    context->PSSetConstantBuffers(0, 2, constants.data());
    Command((pass == 0) ? GAME_AO : BLURS[pass - 1], QUAD, [&] {
      ++seen->game_draws;
      context->Draw(QUAD.vertex_count, 0);
    });
  }
  ray_hook_target = nullptr;
  context->ClearState();
  std::array<UINT, 2> size = {};
  const auto is_one = [](uint16_t texel) { return texel == ONE; };
  seen->white = std::ranges::all_of(Read<uint16_t>(view.scene.ao.srv.Get(), &size), is_one) && std::ranges::all_of(Read<uint16_t>(view.scene.blurred.srv.Get(), &size), is_one);
}

// The first standard sun draw of `view`.
void SunLight(const View& view, bool ssao, Seen* seen, const void* skipped_callback = nullptr) {
  constexpr std::array<FLOAT, 4> DARK = {0.f, 0.f, 0.f, 0.f};
  ID3D11ShaderResourceView* const game_ao = (ssao ? view.scene.blurred : view.scene.white).srv.Get();
  context->ClearRenderTargetView(view.scene.light.rtv.Get(), DARK.data());
  BindSun(view.scene, view.size, SUN_AO_SLOT, game_ao, Row(SUN));
  const std::array<ID3D11ShaderResourceView*, 2> surface = {view.normal.srv.Get(), view.colour.srv.Get()};
  context->PSSetShaderResources(0, 2, surface.data());
  context->PSSetShader(reads_ao.Get(), nullptr, 0);
  TakeMessages("what came before a sun draw");  // whole: behind the draw the word on target 1 can be left out
  Bindings before = Bound();
  Command(SUN, QUAD, [&] {
    seen->ambient = AtSlot(twattila::screen_space_shadows::internal::AMBIENT_SLOT);
    context->Draw(QUAD.vertex_count, 0);
  }, skipped_callback);
  seen->after = AtSlot(SUN_AO_SLOT);
  bindings_changed += (before == Bound()) ? 0 : 1;
  context->ClearState();
  const auto& runtime = module::runtime;
  TakeMessages("a sun draw", std::ranges::any_of(std::array{&runtime.objects, &runtime.mask}, [&](const module::DeviceObjects* objects) {
                 return objects->traced_frame == runtime.frame && !objects->fast_kept.srv;
               }));
  std::array<UINT, 2> size = {};
  seen->light = Read<std::array<uint16_t, 4>>(view.scene.light.srv.Get(), &size);
  seen->open_view = at_sun::internal::runtime.objects.view;
  if (seen->open_view) {
    seen->open = Read<uint16_t>(seen->open_view.Get(), &size);
  }
}

Seen OneFrame(const View& view, const Asked& asked, const void* skipped_callback = nullptr) {
  NextFrame(asked);
  Seen seen;
  ray_hooks = 0;
  ray_hook_first = true;
  if (asked.ssao) AmbientPasses(view, &seen);
  seen.ray_hooks = ray_hooks;
  seen.ray_hook_first = ray_hook_first;
  SunLight(view, asked.ssao, &seen, skipped_callback);
  return seen;
}

size_t LightNotOpen(const Seen& seen) {
  if (seen.light.size() != seen.open.size() || seen.open.empty()) return SIZE_MAX;
  size_t wrong = 0;
  for (size_t index = 0; index < seen.open.size(); ++index) wrong += (seen.light[index][0] != seen.open[index]) ? 1 : 0;
  return wrong;
}

// Everything the marches keep, held, so that no address comes back as another texture's.
std::vector<ComPtr<ID3D11Texture2D>> Textures() {
  std::vector<ComPtr<ID3D11Texture2D>> textures = {at_sun::internal::runtime.objects.texture};
  for (const module::DeviceObjects* objects : {&module::runtime.objects, &module::runtime.mask}) {
    textures.insert(textures.end(), {objects->light_copy, objects->prepared_light.texture, objects->prepared_geometry.texture, objects->prepared_planes.texture, objects->traced.texture,
                                     objects->traced_open.texture, objects->history_open[0].texture, objects->kept_light.texture});
  }
  return textures;
}

// A torch's draw that binds nothing anew at its AO slot.
struct Torch {
  ComPtr<ID3D11ShaderResourceView> view;
  D3D11_SAMPLER_DESC sampler = {};
};
Torch TorchRead(const View& view, bool ssao, bool game_look) {
  core::internal::runtime.settings.ambient_indirect_alone = !game_look;
  BindSun(view.scene, view.size, SUN_AO_SLOT, (ssao ? view.scene.blurred : view.scene.white).srv.Get(), Row(SUN));
  Torch torch;
  Command(TORCHES[0], QUAD, [&] {
    torch.view = AtSlot(SUN_AO_SLOT);
    ComPtr<ID3D11SamplerState> sampler;
    context->PSGetSamplers(0, 1, &sampler);
    if (sampler) sampler->GetDesc(&torch.sampler);
  });
  core::internal::runtime.settings.ambient_indirect_alone = true;
  return torch;
}

bool OneTexelOfOne(ID3D11ShaderResourceView* view) {
  std::array<UINT, 2> size = {};
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  if (view == nullptr) return false;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  ComPtr<ID3D11Texture2D> texture;
  D3D11_TEXTURE2D_DESC desc = {};
  if (SUCCEEDED(resource.As(&texture))) texture->GetDesc(&desc);
  if (desc.Width != 1 || desc.Height != 1 || desc.Format != DXGI_FORMAT_R32_FLOAT) return false;
  return Read<float>(view, &size, &format).front() == 1.f;
}

void TestPictures(const View& view, const View& other) {
  for (const auto& [name, state] : STATES) {
    Asked asked = state;
    // O1, O4.
    std::array<std::vector<Seen>, 2> frames;
    size_t remade = 0;
    for (const bool ssao : {true, false}) {
      asked.ssao = ssao;
      NewBattle();
      std::vector<ComPtr<ID3D11Texture2D>> kept;
      for (UINT frame = 0; frame < 4; ++frame) {
        frames[ssao ? 0 : 1].push_back(OneFrame(view, asked));
        const auto now = Textures();
        if (frame >= 2) {
          for (size_t index = 0; index < now.size(); ++index) remade += (now[index] != kept[index]) ? 1 : 0;
        }
        kept = now;
      }
    }
    size_t apart = 0;
    size_t not_read = 0;
    size_t game_draws = 0;
    bool white = true;
    for (size_t frame = 0; frame < 4; ++frame) {
      apart += Differing(frames[0][frame].open, frames[1][frame].open) + ((frames[0][frame].light == frames[1][frame].light) ? 0 : 1);
      not_read += LightNotOpen(frames[0][frame]);
      game_draws += frames[0][frame].game_draws;
      white = white && frames[0][frame].white;
    }
    Check(apart == 0 && not_read == 0 && BelowOne(frames[0][3].open) >= 0.1, "O1 %s: four frames with the in-game SSAO on and off: %zu texels apart, %zu pixels of the sun draw not the open share (bars 0), %.1f %% of it below 1 (CONTROL, bar 10)",
          name, apart, not_read, 100. * BelowOne(frames[0][3].open));
    Check(game_draws == 0 && white, "O1 %s: %zu of the game's 12 AO passes and blurs drawn (bar 0), their pictures white: %d", name, game_draws, white ? 1 : 0);
    Check(remade == 0 && Textures()[1 + ((asked.strength > 0.f) ? 3 : 11)], "O4 %s: %zu textures made after the second frame (bar 0)", name, remade);
    size_t hooks = 0;
    bool first = true;
    for (const Seen& seen : frames[0]) {
      hooks += seen.ray_hooks;
      first = first && seen.ray_hook_first;
    }
    Check(hooks == 4 && first, "O7 %s: rt_scene.hpp's place in the AO pass's hooks ran %zu times in four frames (bar 4), before the target was white: %d", name, hooks, first ? 1 : 0);

    // O3, in the last frame of each.
    for (const bool ssao : {true, false}) {
      asked.ssao = ssao;
      NewBattle();
      OneFrame(view, asked);
      const Seen seen = OneFrame(view, asked);
      ID3D11ShaderResourceView* const game_view = (ssao ? view.scene.blurred : view.scene.white).srv.Get();
      const Torch nvidia = TorchRead(view, ssao, false);
      const Torch look = TorchRead(view, ssao, true);
      const bool clamped = look.sampler.AddressU == D3D11_TEXTURE_ADDRESS_CLAMP && look.sampler.AddressV == D3D11_TEXTURE_ADDRESS_CLAMP;
      Check(seen.after.Get() == game_view, "O3 %s, SSAO %s: behind the sun draw the slot is the game's: %d", name, ssao ? "on" : "off", seen.after.Get() == game_view ? 1 : 0);
      Check(OneTexelOfOne(nvidia.view.Get()) && (ssao ? (look.view == seen.open_view && clamped) : (look.view.Get() == game_view)),
            "O3 %s, SSAO %s: a torch reads a texel of 1: %d, with Game's Look %s: %d", name, ssao ? "on" : "off", OneTexelOfOne(nvidia.view.Get()) ? 1 : 0,
            ssao ? "the open share, clamped" : "the game's own", (ssao ? (look.view == seen.open_view && clamped) : (look.view.Get() == game_view)) ? 1 : 0);
      BindSun(view.scene, WHOLE, SUN_AO_SLOT, game_view, Row(SUN));
      core::internal::BindAmbientOnEnvironment(context.Get());
      Check(AtSlot(46) == seen.open_view && seen.open_view, "O3 %s, SSAO %s: the reflections' environment reads the open share by the sun draws' view: %d", name, ssao ? "on" : "off",
            AtSlot(46) == seen.open_view ? 1 : 0);
      context->ClearState();
    }
    {
      NewBattle();
      asked.ssao = true;
      OneFrame(view, asked);
      asked.ssao = false;
      OneFrame(view, asked);
      const Torch look = TorchRead(view, false, true);
      Check(look.view == view.scene.white.srv, "O3 %s, SSAO switched off in a battle: a torch with Game's Look reads the game's own: %d", name, (look.view == view.scene.white.srv) ? 1 : 0);
      context->ClearState();
    }

    // O2.
    asked.ssao = true;
    asked.temporal = false;
    NewBattle();
    OneFrame(view, asked);
    const auto alone = OneFrame(view, asked).open;
    NewBattle();
    OneFrame(other, asked);
    const auto before = OneFrame(other, asked).open;
    const auto after = OneFrame(view, asked).open;
    Check(Differing(after, alone) == 0 && Differing(before, alone) > size_t{WIDTH} * HEIGHT / 100, "O2 %s: %zu texels of a frame after another picture not its own (bar 0), the pictures' own apart: %zu (CONTROL)", name,
          Differing(after, alone), Differing(before, alone));
  }
}

void TestSmallViews(const View& view, const View& portrait) {
  // Without the march, as many presents on.
  NewBattle();
  NextFrame({.one_mask = 0});
  NextFrame({.one_mask = 0});
  Seen today;
  AmbientPasses(portrait, &today);
  std::array<UINT, 2> size = {};
  const auto today_ao = Read<uint16_t>(portrait.scene.ao.srv.Get(), &size);
  const auto today_blurred = Read<uint16_t>(portrait.scene.blurred.srv.Get(), &size);
  for (const auto& [name, state] : STATES) {
    for (const bool before : {true, false}) {
      NewBattle();
      OneFrame(view, state);
      NextFrame(state);
      Seen main_view;
      Seen small_view;
      if (before) AmbientPasses(portrait, &small_view);
      AmbientPasses(view, &main_view);
      if (!before) AmbientPasses(portrait, &small_view);
      const auto ao_texels = Read<uint16_t>(portrait.scene.ao.srv.Get(), &size);
      const auto blurred_texels = Read<uint16_t>(portrait.scene.blurred.srv.Get(), &size);
      SunLight(view, true, &main_view);
      const Torch look = TorchRead(view, true, true);
      Check(Differing(ao_texels, today_ao) == 0 && Differing(blurred_texels, today_blurred) == 0 && small_view.game_draws == today.game_draws && !small_view.white && !today.white,
            "O5 %s: a small view's AO pass %s the main one: %zu texels of its picture, %zu of its blurs' apart from today's (bars 0), %zu of its draws run (%zu today)", name,
            before ? "before" : "after", Differing(ao_texels, today_ao), Differing(blurred_texels, today_blurred), small_view.game_draws, today.game_draws);
      Check(main_view.white && main_view.game_draws == 0 && look.view == main_view.open_view && main_view.open_view && LightNotOpen(main_view) == 0,
            "O5 %s: the main view beside it (%s): white %d, a torch's Game's Look the open share %d", name, before ? "after" : "before", main_view.white ? 1 : 0,
            (look.view == main_view.open_view) ? 1 : 0);
      context->ClearState();
    }
  }
}

void TestPlants(const View& plain, const Recorded& recorded) {
  const View marked = MakeView(WithStencil(recorded, [](UINT x) { return COLUMNS[(x / COLUMN) % COLUMNS.size()]; }));
  for (const auto& [name, state] : STATES) {
    std::array<Seen, 2> seen;
    size_t wrong = 0;
    size_t signs = 0;
    for (const bool plants : {false, true}) {
      NewBattle();
      seen[plants ? 1 : 0] = OneFrame(plants ? marked : plain, state);
      if (!plants) continue;
      const module::DeviceObjects& objects = (state.strength > 0.f ? module::runtime.objects : module::runtime.mask);
      Require(static_cast<bool>(objects.prepared_planes.level_srvs[0]), "the prepared planes");
      D3D11_TEXTURE2D_DESC desc = {};
      objects.prepared_planes.texture->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> staging;
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "the planes' copy");
      context->CopyResource(staging.Get(), objects.prepared_planes.texture.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the planes");
      const UINT by = WIDTH / desc.Width;
      for (UINT y = 0; y < desc.Height; ++y) {
        const auto* row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch);
        for (UINT x = 0; x < desc.Width; ++x) {
          const uint32_t word = row[x * 2];
          if ((word & 0x7FFFFFFFu) == 0x3F800000u) continue;  // the sky
          const uint8_t stencil = COLUMNS[(x * by / COLUMN) % COLUMNS.size()];
          const bool sign = (word & 0x80000000u) != 0u;
          signs += sign ? 1 : 0;
          wrong += (sign != (stencil == 0x11 || stencil == 0x51)) ? 1 : 0;
        }
      }
      context->Unmap(staging.Get(), 0);
    }
    const size_t apart = Differing(seen[0].open, seen[1].open);
    Check(wrong == 0 && signs != 0 && apart > size_t{WIDTH} * HEIGHT / 1000, "O6 %s: %zu of the prepared planes' texels with another sign than their column's (bar 0; %zu signs), the open share apart from the unmarked one's on %zu pixels (bar 1 in 1000)",
          name, wrong, signs, apart);

    // The marks are asked with no history at all.
    Asked raw = state;
    raw.reconstructing = true;
    raw.resolution = 0.f;
    NewBattle();
    OneFrame(plain, raw);
    NextFrame(raw);
    D3D11_DEPTH_STENCIL_DESC writes = {.DepthEnable = FALSE, .DepthFunc = D3D11_COMPARISON_ALWAYS, .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF};
    writes.FrontFace = {D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
    writes.BackFace = writes.FrontFace;
    ComPtr<ID3D11DepthStencilState> state_object;
    ComPtr<ID3D11DepthStencilView> target;
    const View scene = MakeView(recorded);
    const D3D11_DEPTH_STENCIL_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    Require(SUCCEEDED(device->CreateDepthStencilState(&writes, &state_object)) && SUCCEEDED(device->CreateDepthStencilView(scene.scene.depth.Get(), &view_desc, &target)), "the G-buffer draws' stencil");
    std::array<uint32_t, 3> found = {};
    for (size_t thing = 0; thing < found.size(); ++thing) {
      context->ClearState();
      const D3D11_VIEWPORT place = {.TopLeftX = 64.f * static_cast<float>(thing), .Width = 32.f, .Height = 32.f, .MaxDepth = 1.f};
      context->RSSetViewports(1, &place);
      context->RSSetState(game_rasterizer.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
      context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);
      context->OMSetDepthStencilState(state_object.Get(), 1);
      context->OMSetRenderTargets(0, nullptr, target.Get());
      Command(0x5EED0010u + static_cast<uint32_t>(thing), QUAD, [] { context->Draw(QUAD.vertex_count, 0); });
    }
    context->ClearState();
    std::array<UINT, 2> size = {};
    const auto words = Read<uint32_t>(scene.scene.depth_srv.Get(), &size);
    for (size_t thing = 0; thing < found.size(); ++thing) found[thing] = (words[size_t{WIDTH} * 16 + 64 * thing + 16] >> 24) & 0x30u;
    Check(found == std::array<uint32_t, 3>{0x10u, 0x30u, 0x20u}, "O6 %s: under Ray Reconstruction at Full a leaf, a branch and a unit are marked 0x%02X, 0x%02X, 0x%02X (bar 0x10, 0x30, 0x20)", name, found[0],
          found[1], found[2]);
  }
}

void TestAlone(const View& view) {
  const Asked alone = STATES[1].second;
  // O8: the shared march with the Light Bounce's rows at the occlusion's.
  {
    std::array<std::vector<std::vector<uint16_t>>, 2> open;
    std::array<std::array<std::vector<std::array<uint32_t, 2>>, 2>, 2> surfaces;  // the prepared geometry and planes
    for (const bool shared : {true, false}) {
      Asked asked = alone;
      asked.strength = (shared ? 1.f : 0.f);
      asked.bounce_radius = (shared ? 12.5f : 20.f);
      NewBattle();
      for (UINT frame = 0; frame < 4; ++frame) open[shared ? 0 : 1].push_back(OneFrame(view, asked).open);
      std::array<UINT, 2> size = {};
      const module::DeviceObjects& objects = (shared ? module::runtime.objects : module::runtime.mask);
      Require(static_cast<bool>(objects.traced_open.srv), "the march's open share");
      open[shared ? 0 : 1].push_back(Read<uint16_t>(objects.traced_open.srv.Get(), &size));
      open[shared ? 0 : 1].push_back(Read<uint16_t>(objects.history_open[objects.history_index].srv.Get(), &size));
      surfaces[shared ? 0 : 1] = {Read<std::array<uint32_t, 2>>(objects.prepared_geometry.level_srvs[0].Get(), &size),
                                  Read<std::array<uint32_t, 2>>(objects.prepared_planes.level_srvs[0].Get(), &size)};
    }
    size_t apart = 0;
    std::string each;
    for (size_t picture = 0; picture < open[0].size(); ++picture) {
      apart += Differing(open[0][picture], open[1][picture]);
      each += " " + std::to_string(Differing(open[0][picture], open[1][picture]));
    }
    std::array<size_t, 2> places = {};
    for (size_t picture = 0; picture < places.size(); ++picture) {
      for (size_t texel = 0; texel < surfaces[0][picture].size(); ++texel) places[picture] += (surfaces[0][picture][texel] != surfaces[1][picture][texel]) ? 1 : 0;
    }
    Check(apart == 0, "O8 alone: %zu texels of four frames' open share, the last trace's and the last resolve's apart from the shared march's (bar 0): each%s; of the geometry %zu, of the planes %zu",
          apart, each.c_str(), places[0], places[1]);
  }
  // O9.
  {
    std::array<std::vector<std::array<uint16_t, 4>>, 2> bounced;
    size_t remade = 0;
    std::array<UINT, 2> sizes = {};
    for (const bool mask : {false, true}) {
      Asked asked = alone;
      asked.one_mask = (mask ? 3 : 0);
      asked.strength = 1.f;
      asked.rays = true;
      NewBattle();
      traced_by_rays = 0;
      std::vector<ComPtr<ID3D11Texture2D>> kept;
      for (UINT frame = 0; frame < 4; ++frame) {
        OneFrame(view, asked);
        const auto now = Textures();
        if (frame >= 2) {
          for (size_t index = 0; index < now.size(); ++index) remade += (now[index] != kept[index]) ? 1 : 0;
        }
        kept = now;
      }
      std::array<UINT, 2> size = {};
      const module::DeviceObjects& objects = module::runtime.objects;
      Require(static_cast<bool>(objects.history[objects.history_index].srv), "the rays' bounce");
      bounced[mask ? 1 : 0] = Read<std::array<uint16_t, 4>>(objects.history[objects.history_index].srv.Get(), &size);
      if (mask) sizes = {size[0], module::runtime.mask.bounce_scale};
    }
    Check(bounced[0] == bounced[1] && remade == 0 && sizes == std::array<UINT, 2>{WIDTH / 4, 2u} && traced_by_rays == 4,
          "O9 alone beside the rays' bounce: its texels the same as without the march: %d, %u wide (bar %u) beside a march at 1 / %u (bar 2), %zu textures made after the second frame (bar 0), %zu traces of the rays in four frames",
          (bounced[0] == bounced[1]) ? 1 : 0, sizes[0], WIDTH / 4, sizes[1], remade, traced_by_rays);
  }
  // O10.
  {
    size_t there = 0;
    for (const bool ssao : {true, false}) {
      Asked asked = alone;
      asked.ssao = ssao;
      NewBattle();
      OneFrame(view, asked);
      there += OneFrame(view, asked).ambient ? 1 : 0;
    }
    Check(there == 2, "O10 alone: the factor of the game's ambient light at %zu of 2 sun draws (bar 2)", there);
  }
  // O11.
  {
    const void* const march = &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(at_sun::internal::OnSunDraw)>>;
    NewBattle();
    OneFrame(view, alone);
    OneFrame(view, alone, march);
    const bool after_one = (NextFrame(alone), bounce::SharesMask());
    Seen seen;
    SunLight(view, false, &seen, march);
    NextFrame(alone);
    const bool after_two = bounce::SharesMask();
    const Seen today = OneFrame(view, alone);
    const bool memory = static_cast<bool>(module::runtime.mask.device);
    Asked changed = alone;
    changed.resolution = 3.f;
    NextFrame(changed);
    Check(after_one && !after_two && !today.white && !memory && bounce::SharesMask(),
          "O11 alone: no march before the sun draw in one frame: still on %d; in two: on %d (bar 0), today's AO in the pass %d, memory kept %d (bar 0); another row: on again %d", after_one ? 1 : 0,
          after_two ? 1 : 0, today.white ? 0 : 1, memory ? 1 : 0, bounce::SharesMask() ? 1 : 0);

    NewBattle();
    OneFrame(view, alone);
    NextFrame(alone);
    const Texture multisampled_depth = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, nullptr, 0, 4);
    const Texture multisampled_light = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 0, 4);
    BindSun(view.scene, WHOLE, SUN_AO_SLOT, view.scene.white.srv.Get(), Row(SUN));
    context->PSSetShaderResources(3, 1, multisampled_depth.srv.GetAddressOf());
    context->OMSetRenderTargets(1, multisampled_light.rtv.GetAddressOf(), nullptr);
    Command(SUN, QUAD, [] {});
    context->ClearState();
    NextFrame(alone);
    Check(!bounce::SharesMask(), "O11 alone: after one frame with the game's MSAA: on %d (bar 0)", bounce::SharesMask() ? 1 : 0);
    NextFrame(changed);
    const bool after_row = bounce::SharesMask();
    SunLight(view, false, &seen);
    NextFrame(changed);
    Check(!after_row && bounce::SharesMask(), "O11 alone: another row while the game's MSAA stays: on %d (bar 0); after a frame without it: on again %d", after_row ? 1 : 0,
          bounce::SharesMask() ? 1 : 0);

    NewBattle();
    OneFrame(view, alone);
    Asked off = alone;
    off.ambient = false;
    NextFrame(off);
    Check(!bounce::SharesMask() && !module::runtime.mask.device, "O11 alone: GT-VBAO off: on %d, its memory kept %d (bars 0)", bounce::SharesMask() ? 1 : 0, module::runtime.mask.device ? 1 : 0);
  }
  // O12.
  {
    std::array<std::vector<uint16_t>, 2> half;
    for (const bool reconstructing : {false, true}) {
      Asked asked = alone;
      asked.reconstructing = reconstructing;
      NewBattle();
      for (UINT frame = 0; frame < 3; ++frame) half[reconstructing ? 1 : 0] = OneFrame(view, asked).open;
    }
    Check(Differing(half[0], half[1]) == 0, "O12 alone: under Ray Reconstruction at Half %zu texels apart from without it (bar 0)", Differing(half[0], half[1]));
    Asked raw = alone;
    raw.reconstructing = true;
    raw.resolution = 0.f;
    NewBattle();
    const auto first = OneFrame(view, raw).open;
    const auto next = OneFrame(view, raw).open;
    module::runtime.frame += 62;
    const auto later = OneFrame(view, raw).open;
    size_t shaded = 0;
    size_t aside = 0;
    size_t again = 0;
    for (size_t y = 0; y < HEIGHT; ++y) {
      for (size_t x = 0; x + 64 < WIDTH; ++x) {
        const size_t index = y * WIDTH + x;
        if (first[index] == ONE || first[index + 64] == ONE || later[index] == ONE) continue;
        ++shaded;
        aside += (first[index] == first[index + 64]) ? 1 : 0;
        again += (first[index] == later[index]) ? 1 : 0;
      }
    }
    // 32 sectors: by chance two values of one place are often the same. Compared with another frame's, which no pattern ties.
    size_t chance = 0;
    for (size_t index = 0; index < first.size(); ++index) chance += (first[index] != ONE && next[index] != ONE && first[index] == next[index]) ? 1 : 0;
    const double by_chance = static_cast<double>(chance) / static_cast<double>(std::max<size_t>(shaded, 1));
    const double frames_on = static_cast<double>(again) / static_cast<double>(std::max<size_t>(shaded, 1));
    const double texels_on = static_cast<double>(aside) / static_cast<double>(std::max<size_t>(shaded, 1));
    Check(shaded > size_t{WIDTH} * HEIGHT / 20 && Differing(first, next) > shaded / 4 && std::max(frames_on, texels_on) <= by_chance + 0.05,
          "O12 alone: under Ray Reconstruction at Full %zu texels apart from the next frame's (bar a quarter of %zu); the same value 64 frames on %.1f %%, 64 texels aside %.1f %% (bar 5 above the next frame's %.1f)",
          Differing(first, next), shaded, 100. * frames_on, 100. * texels_on, 100. * by_chance);
  }
  // O14: the same frame number each time; no hook tells a cut here (no camera is watched), so the word stays.
  {
    std::array<std::vector<uint16_t>, 3> open;  // a first frame; behind three others with the cut told, and without
    for (size_t arm = 0; arm < open.size(); ++arm) {
      NewBattle();
      for (UINT frame = 0; frame < 3; ++frame) {
        if (arm == 0) {
          NextFrame(alone);
        } else {
          OneFrame(view, alone);
        }
      }
      twattila::camera_cut::frame_cut.store(arm == 1);
      open[arm] = OneFrame(view, alone).open;
      twattila::camera_cut::frame_cut.store(false);
    }
    Check(Differing(open[0], open[1]) == 0 && Differing(open[0], open[2]) > size_t{WIDTH} * HEIGHT / 100,
          "O14 alone: a camera cut: %zu texels apart from a first frame's (bar 0), without the cut %zu (CONTROL)", Differing(open[0], open[1]), Differing(open[0], open[2]));
  }
}

void TestSwitch(const View& view) {
  for (const auto& [name, state] : STATES) {
    Asked off = state;
    off.one_mask = 0;
    struct Pictures {
      Seen seen;
      std::vector<uint16_t> ao;
      std::vector<std::array<uint16_t, 4>> bounce;
    };
    // `frames` of a battle, the march on in the third to the fifth; the first `undrawn` are presents alone.
    const auto play = [&](UINT undrawn, UINT frames) {
      NewBattle();
      Pictures last;
      for (UINT frame = 0; frame < frames; ++frame) {
        if (frame < undrawn) {
          NextFrame(off);
        } else {
          last.seen = OneFrame(view, (frame >= 2 && frame < 5) ? state : off);
        }
      }
      std::array<UINT, 2> size = {};
      last.ao = Read<uint16_t>(view.scene.ao.srv.Get(), &size);
      if (state.strength > 0.f) {
        const module::DeviceObjects& objects = module::runtime.objects;
        Require(static_cast<bool>(objects.history[objects.history_index].srv), "the bounce");
        last.bounce = Read<std::array<uint16_t, 4>>(objects.history[objects.history_index].srv.Get(), &size);
      }
      return last;
    };
    const Pictures fresh_on = play(2, 5);
    const Pictures on = play(0, 5);
    Check(on.seen.white && LightNotOpen(on.seen) == 0 && Differing(on.seen.open, fresh_on.seen.open) == 0 && on.bounce == fresh_on.bounce,
          "O15 %s: switched on in a battle: it runs %d, %zu texels of the open share apart from a battle's that begins so (bar 0), the bounce the same %d", name,
          (on.seen.white && LightNotOpen(on.seen) == 0) ? 1 : 0, Differing(on.seen.open, fresh_on.seen.open), on.bounce == fresh_on.bounce ? 1 : 0);
    const Pictures fresh_off = play(5, 8);
    const Pictures switched_off = play(0, 8);
    const bool kept = module::runtime.mask.device || module::runtime.objects.form != module::Form::BOUNCE || module::runtime.objects.traced_open.texture;
    Check(!switched_off.seen.white && Differing(switched_off.ao, fresh_off.ao) == 0 && switched_off.seen.light == fresh_off.seen.light && switched_off.bounce == fresh_off.bounce && !kept,
          "O15 %s: switched off again: today's pass runs %d, %zu texels of its AO apart from a battle's that begins so (bar 0), the sun draw the same %d, the bounce %d, a texture of the march kept %d (bar 0)", name,
          switched_off.seen.white ? 0 : 1, Differing(switched_off.ao, fresh_off.ao), switched_off.seen.light == fresh_off.seen.light ? 1 : 0, switched_off.bounce == fresh_off.bounce ? 1 : 0, kept ? 1 : 0);
  }
}

// O7's other half: the add-on's own order.
void TestOrder(const std::string& path) {
  const std::vector<uint8_t> bytes = ReadFile(path);
  const std::string text(bytes.begin(), bytes.end());
  constexpr std::array<const char*, 9> ORDER = {"ao_at_sun::Install(", "material_id::InstallMarks(", "rt_scene::InstallSunDraws(", "ao_pass::Install(", "rt_scene::Install(",
                                                "ao_pass::InstallShared(", "ao_readers::Install(", "rt_scene::OnTorchAmbientDraw", "light_bounce::Install("};
  constexpr std::array<const char*, 7> PRESENT = {"light_bounce::internal::one_mask =", "light_bounce::Update(", "multi_bounce_ao =", "rt_scene::Configure(", "light_bounce::Share(", "ao_pass::Update(", "ao_at_sun::Update("};
  const auto in_order = [&text](std::span<const char* const> names) {
    size_t at = 0;
    for (const char* name : names) {
      const size_t found = text.find(std::string("  twattila::") + name);
      const size_t inside = (found != std::string::npos) ? found : text.find(name);
      if (inside == std::string::npos || inside < at) {
        std::printf("     %s is not behind the one before it\n", name);
        return false;
      }
      at = inside;
    }
    return true;
  };
  Check(in_order(ORDER) && in_order(PRESENT), "O7 the add-on installs its hooks, and presents, in this file's order");
}

int Run(int argc, char** argv) {
  Require(argc >= 3, "tests.exe <frames.txt> <addon.cpp>");
  const std::vector<Recorded> recorded = ReadFrames(argv[1]);
  Require(recorded.size() >= 2, "two recorded frames");
  tables = ReadTables(argv[2]);
  Require(tables.sun_draws.size() == 50 && tables.at_sun, "the add-on's 50 sun draws, the AO at them installed");
  Require(module::MASK_BUILT, "the march's shaders in the embedded folder");
  MakeDevice();
  std::printf("     the D3D11 debug layer: %s\n", debug_layer ? "on" : "not there");
  const auto reader = Compile("Texture2D<float> ao : register(t4); float4 main(float4 p : SV_Position) : SV_Target { uint2 s; ao.GetDimensions(s.x, s.y); "
                              "return float4(ao.Load(int3(min(uint2(p.xy), s - 1), 0)).xxx, 1.f); }", "ps_5_0");
  Require(SUCCEEDED(device->CreatePixelShader(reader->GetBufferPointer(), reader->GetBufferSize(), nullptr, &reads_ao)), "the sun draw's shader");
  game_device.back_buffer = {};
  game_device.back_buffer.texture.width = WIDTH;
  game_device.back_buffer.texture.height = HEIGHT;
  swapchain.owner = &game_device;

  // As Attila's DllMain (TestOrder).
  static constexpr std::array<uint32_t, 1> GAME_PASSES = {GAME_AO};
  static constexpr std::array<ao::AmbientOcclusionDraw, 1> AO_DRAWS = {{
      {.shader_hash = GAME_AO, .bitmask = __ao_bitmask, .sky = __ao_bitmask_sky, .upsample = __ao_upsample, .resolve = __ao_resolve, .denoise = __ao_denoise, .blurs = BLURS,
       .frame_offset = offsetof(ShaderInjectData, ssao_frame)},
  }};
  static constexpr ao::AmbientOcclusionDraw AT_SUN = {.bitmask = __ao_at_sun_bitmask, .sky = __ao_at_sun_bitmask_sky, .upsample = __ao_at_sun_upsample, .resolve = __ao_at_sun_resolve,
                                                      .denoise = __ao_at_sun_denoise, .frame_offset = offsetof(ShaderInjectData, ssao_frame)};
  static constexpr std::array<marks::MarkedShader, 3> MARKED = {{{0x5EED0010, marks::MARK_STRAND}, {0x5EED0011, marks::MARK_STRAND_ONE_SIDED}, {0x5EED0012, marks::MARK_UNIT}}};
  renodx::utils::resource::shared.RegisterModule();
  at_sun::Install({.game_passes = GAME_PASSES, .pass = &AT_SUN}, tables.sun_draws);
  core::internal::host.sun_ao_whole_view = tables.whole_view;
  marks::InstallMarks(MARKED);
  core::InstallSunDraws(tables.sun_draws, 8, 4);
  ao::Install(AO_DRAWS, &settings, sizeof(settings), tables.sun_draws);
  action::Register(RayHook, {.shader_hash = GAME_AO, .command_types = action::COMMAND_TYPE_DIRECT_DRAW});
  ao::InstallShared(AO_DRAWS);
  twattila::ao_readers::Install(tables.readers);
  for (const uint32_t shader_hash : core::TORCH_AO_SHADERS) {
    action::Register(core::OnTorchAmbientDraw, {.shader_hash = shader_hash, .command_types = action::COMMAND_TYPE_DIRECT_DRAW});
  }
  bounce::Install(tables.sun_draws);
  core::internal::runtime.settings.ambient_indirect_alone = true;
  twattila::screen_space_shadows::internal::runtime.ambient_patched.insert_or_assign(SUN, false);

  const Recorded unmarked = WithStencil(recorded[0], [](UINT) { return uint8_t{1}; });
  TestOrder(argv[2]);
  {
    const View view = MakeView(unmarked);
    const auto asked = [&](std::string_view part) { return argc < 4 || part == argv[3]; };
    if (asked("pictures")) TestPictures(view, MakeView(WithStencil(recorded[1], [](UINT) { return uint8_t{1}; })));
    TakeMessages("the pictures");
    if (asked("small")) TestSmallViews(view, MakeView(unmarked, SMALL));
    TakeMessages("the small views");
    if (asked("plants")) TestPlants(view, unmarked);
    TakeMessages("the plants");
    if (asked("alone")) TestAlone(view);
    TakeMessages("the march alone");
    if (asked("switch")) TestSwitch(view);
    TakeMessages("the switch in a battle");
  }
  Check(bindings_changed == 0, "O13 %zu sun draws with a binding left changed (bar 0)", bindings_changed);
  Check(debug_layer && debug_messages == 0, "O13 the D3D11 debug layer: %zu errors and warnings (bar 0)%s", debug_messages, debug_layer ? "" : ": NOT RUN, no debug layer on this PC");
  for (const std::string& line : log_lines) {
    if (line.find("refused") != std::string::npos || line.find("could not") != std::string::npos) std::printf("     log: %s\n", line.c_str());
  }
  std::printf("%d failed\n%s\n", failures, failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}

}  // namespace one_mask
