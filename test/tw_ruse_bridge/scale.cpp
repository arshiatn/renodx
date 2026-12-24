// R.U.S.E. under its own Render size reduction (Option.ini MainRTDivider), on the GPU at a 3840 x 2160 back buffer, with the
// add-on's own functions (src/games/ruse/bridge.hpp, ray_tracing.hpp). argv: the census cso folder, the upscaler (dlss /
// fsr / xess), "pure" for a device with the game's flags (0x52: no Get call answers for most states).
// T1. A frame's passes in the game's order (run_rn2_rt_084045's trace, the scene's data: the bloom half the main pass's
//     size, the feedback a quarter), for three displays, the menu's four dividers and both ways its pool may lay the
//     surfaces out (the pass's own size; one of 2048 x 2048 for the sprite atlas and the main pass): from the second frame
//     the pre-pass and the main pass are scene draws and nothing else is, the jitter on them alone. The same with the
//     anti-aliasing off (the ambient occlusion alone), after a menu frame with a post and no camera pass; the game's MSAA
//     told by the main pass, not by the shadow map; Rays Replace Shadow Maps leaves the water simulation's draws.
// T2. The depth and the motion (tests.cpp 2 and 4) read from a pooled depth larger than the scene; the ground's copy too.
// T3. The jitter at 1920 x 1080 (tests.cpp 5) and its pattern's length: 8 positions at 100 %, 32 at 50 %.
// T4. The upscaler from 1920 x 1080 to 3840 x 2160: a result each frame after the first, flat pixels within 3 codes (with
//     DLSS by preset K; its presets L and M darken a flat bright area by themselves, at 100 % too, and are printed), the
//     game's small scene the mean of the result's 2 x 2 pixels within 1 code; at 100 % the result in the scene alone.
// T5. The final post once more over the back buffer's HDR copy: its whole picture above 1, corners too, from the game's
//     scene and from the upscaler's; the game's copy left out, the next draw kept; the device's state as it was; the
//     HUD-less image that picture; a frame without the copy ends it; at 100 % nothing.
// T6. The texture bias on what reaches the device: log2(render / display) - 1 (XeSS without the - 1) over the game's own.
// T7. The size changed in a session and back: everything made again once, the same ambient occlusion after it.
// Then what the passes cost, printed.
#include "test/tw_ruse_bridge/scene.hpp"

#include <embed/ground_depth.h>

#include <format>
#include <set>
#include <utility>

namespace rays = ruse::ray_tracing;

constexpr UINT HALF_WIDTH = DISPLAY_WIDTH / 2;
constexpr UINT HALF_HEIGHT = DISPLAY_HEIGHT / 2;
constexpr UINT POOL = 2048;  // the sprite atlas's side, the smallest pooled surface

// The final post's stand-in: the scene times c0.x (above 1), the uv it reads the scene by, as the game's post passes it.
constexpr char POST_PS[] = R"(
sampler2D scene : register(s0);
float4 scale : register(c0);
float4 main(float2 corner : TEXCOORD0, float2 uv : TEXCOORD1) : COLOR0 { return float4(tex2D(scene, uv).r * scale.x, uv, 1); })";

// What reaches the device's SetSamplerState (T6), under the add-on's hook.
static std::array<float, 16> bias_set = {};
static SetSamplerStateFn device_set_sampler_state = nullptr;
static HRESULT STDMETHODCALLTYPE RecordSamplerState(IDirect3DDevice9* native, DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) {
  if (type == D3DSAMP_MIPMAPLODBIAS && sampler < bias_set.size()) bias_set[sampler] = std::bit_cast<float>(value);
  return device_set_sampler_state(native, sampler, type, value);
}

static size_t CountLogged(std::string_view text) {
  return static_cast<size_t>(std::ranges::count_if(logged, [text](const std::string& line) { return line.find(text) != std::string::npos; }));
}

// Everything of the device a draw reads or writes that a Get call answers for (not on a pure device).
static std::vector<uint32_t> DeviceState(IDirect3DDevice9Ex* host) {
  std::vector<uint32_t> values;
  const auto add = [&](const auto& value) {
    const size_t at = values.size();
    values.resize(at + ((sizeof(value) + 3) / 4));
    std::memcpy(values.data() + at, &value, sizeof(value));
  };
  for (DWORD index = 7; index < 210; ++index) {
    DWORD value = 0;
    host->GetRenderState(static_cast<D3DRENDERSTATETYPE>(index), &value);
    add(value);
  }
  for (DWORD sampler = 0; sampler < 16; ++sampler) {
    for (DWORD type = 1; type <= 13; ++type) {
      DWORD value = 0;
      host->GetSamplerState(sampler, static_cast<D3DSAMPLERSTATETYPE>(type), &value);
      add(value);
    }
    ComPtr<IDirect3DBaseTexture9> texture;
    host->GetTexture(sampler, texture.GetAddressOf());
    add(texture.Get());
  }
  for (DWORD index = 0; index < 4; ++index) {
    ComPtr<IDirect3DSurface9> target;
    host->GetRenderTarget(index, target.GetAddressOf());
    add(target.Get());
  }
  ComPtr<IDirect3DSurface9> depth;
  host->GetDepthStencilSurface(depth.GetAddressOf());
  add(depth.Get());
  D3DVIEWPORT9 viewport = {};
  host->GetViewport(&viewport);
  add(viewport);
  RECT scissor = {};
  host->GetScissorRect(&scissor);
  add(scissor);
  ComPtr<IDirect3DVertexShader9> vertex_shader;
  ComPtr<IDirect3DPixelShader9> pixel_shader;
  ComPtr<IDirect3DVertexDeclaration9> declaration;
  ComPtr<IDirect3DVertexBuffer9> stream;
  ComPtr<IDirect3DIndexBuffer9> indices;
  UINT offset = 0;
  UINT stride = 0;
  host->GetVertexShader(vertex_shader.GetAddressOf());
  host->GetPixelShader(pixel_shader.GetAddressOf());
  host->GetVertexDeclaration(declaration.GetAddressOf());
  host->GetStreamSource(0, stream.GetAddressOf(), &offset, &stride);
  host->GetIndices(indices.GetAddressOf());
  add(vertex_shader.Get());
  add(pixel_shader.Get());
  add(declaration.Get());
  add(stream.Get());
  add(indices.Get());
  add(offset);
  add(stride);
  std::array<float, 1024> vertex_constants = {};
  std::array<float, 896> pixel_constants = {};
  host->GetVertexShaderConstantF(0, vertex_constants.data(), 256);
  host->GetPixelShaderConstantF(0, pixel_constants.data(), 224);
  add(vertex_constants);
  add(pixel_constants);
  return values;
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  REQUIRE(argc > 2);
  const std::string census = argv[1];
  const std::string upscaler = argv[2];
  const bool pure = argc > 3 && std::string_view(argv[3]) == "pure";
  Devices devices = pure ? MakeDevices(D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE | D3DCREATE_FPU_PRESERVE) : MakeDevices();
  auto* host = devices.host.Get();
  std::printf("%s device, %s\n", pure ? "the game's pure" : "a plain", upscaler.c_str());

  mock::Device proxy_device;
  proxy_device.native = devices.proxy;
  renodx::utils::device_proxy::proxy_device_reshade = &proxy_device;
  struct HostDevice : mock::Device {
    IDirect3DDevice9Ex* host = nullptr;
    uint64_t get_native() const override { return reinterpret_cast<uint64_t>(host); }
    reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d9; }
  } host_device;
  host_device.host = host;
  GameList command_list;
  command_list.owner = &host_device;
  command_list.Bind(0);

  auto& state = bridge::state;
  const uint32_t row_upscaler = (upscaler == "fsr") ? twattila::dlaa_bridge::UPSCALER_FSR
                                                    : ((upscaler == "xess") ? twattila::dlaa_bridge::UPSCALER_XESS : twattila::dlaa_bridge::UPSCALER_DLSS);
  const Matrix view_projection = ToDouble(VIEW_PROJECTION);
  const std::array<float, 16> inverse_float = ToFloat(Inverse(view_projection));
  const Matrix inverse = ToDouble(inverse_float);
  const Ground ground = MakeGround(inverse);
  const auto handle = [](const auto& object) { return reinterpret_cast<uint64_t>(object.Get()); };
  const auto register_depth = [&](const ComPtr<IDirect3DSurface9>& depth) {
    bridge::OnInitDepthView(&host_device, {}, reshade::api::resource_usage::depth_stencil,
                            reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                            {handle(depth)});
  };
  // A fresh bridge at a display and a render size, with the trace's camera.
  const auto fresh = [&](UINT display_width, UINT display_height, UINT width, UINT height) {
    state = bridge::State{};
    state.display_width = display_width;
    state.display_height = display_height;
    state.width = width;
    state.height = height;
    state.upscaler = row_upscaler;
    state.enabled = true;
    std::ranges::copy(VIEW_PROJECTION, state.camera.begin());
    std::ranges::copy(inverse_float, state.camera.begin() + 16);
    state.camera[32] = RENDER_DT;
    state.camera_valid = true;
  };
  const auto evaluate = [&] { bridge::Evaluate(&command_list, __bridge_quad, __bridge_prepare, __bridge_writeback); };

  GroundDraw ground_draw;
  const std::vector<uint8_t> ground_vs = ReadFile(census + R"(\0xF01502EA.vs_3_0.cso)");
  REQUIRE(!ground_vs.empty());
  REQUIRE(SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(ground_vs.data()), ground_draw.shader.GetAddressOf())));
  constexpr std::array<D3DVERTEXELEMENT9, 2> GROUND_LAYOUT = {{{0, 0, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(GROUND_LAYOUT.data(), ground_draw.layout.GetAddressOf())));
  const auto pixel_shader = [&](const char* source) {
    const ComPtr<ID3DBlob> code = Compile(source, "ps_3_0");
    ComPtr<IDirect3DPixelShader9> shader;
    REQUIRE(SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()), shader.GetAddressOf())));
    return shader;
  };
  const ComPtr<IDirect3DPixelShader9> jitter_ps = pixel_shader(JITTER_PS);
  const ComPtr<IDirect3DPixelShader9> flat_ps = pixel_shader(FLAT_PS);
  const auto top_left = [&](UINT width, UINT height) {
    const D3DVIEWPORT9 viewport = {.X = 0, .Y = 0, .Width = width, .Height = height, .MinZ = 0.f, .MaxZ = 1.f};
    host->SetViewport(&viewport);
  };
  // The ground (and a floating plateau) into a depth's top left, `camera` in c0-c3 (null: what OnDraw left there).
  const auto draw_ground = [&](const ComPtr<IDirect3DSurface9>& target, const ComPtr<IDirect3DSurface9>& depth, UINT width, UINT height,
                               float background, float foreground, const std::array<float, 16>* camera) {
    host->SetRenderTarget(0, target.Get());
    host->SetDepthStencilSurface(depth.Get());
    top_left(width, height);
    host->Clear(0, nullptr, D3DCLEAR_TARGET | ((depth != nullptr) ? D3DCLEAR_ZBUFFER : 0), D3DCOLOR_COLORVALUE(background, background, background, 1.f), 1.f, 0);
    host->SetRenderState(D3DRS_ZENABLE, (depth != nullptr) ? TRUE : FALSE);
    host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    host->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    const std::array<float, 4> colour = {foreground, foreground, foreground, 1.f};
    host->SetPixelShaderConstantF(0, colour.data(), 1);
    DrawGround(host, ground_draw, flat_ps.Get(), ground, camera, VIEW_PROJECTION);
    host->SetDepthStencilSurface(nullptr);
  };

  // T1. The pass list.
  {
    struct Surfaces {
      ComPtr<IDirect3DSurface9> pool, pool_depth, pre_pass, main_depth, main, shadow, shadow_depth, reduced, back, back_depth;
    };
    struct Seen {
      std::string wrong;  // a pass taken for a scene draw that isn't one, or the other way round
      size_t scene_draws = 0;
      size_t jittered = 0;
      bool water_skipped = false;
      bool shadow_skipped = false;
      bool other_skipped = false;
    };
    size_t rows = 0;
    size_t rows_right = 0;
    const auto texture_surface = [&](D3DFORMAT format, UINT width, UINT height, UINT usage) {
      const ComPtr<IDirect3DTexture9> texture = MakeTarget(host, format, usage, width, height);
      REQUIRE(texture != nullptr);
      return Level(texture.Get());
    };
    const auto play = [&](UINT display_width, UINT display_height, double divider, bool pooled, bool anti_aliasing, bool menu_first, int samples) {
      const UINT width = static_cast<UINT>(display_width / divider);
      const UINT height = static_cast<UINT>(display_height / divider);
      if (pooled && (width > POOL || height > POOL)) return;
      ++rows;
      fresh(display_width, display_height, display_width, display_height);
      rays::state = rays::State{};
      state.enabled = anti_aliasing;
      Surfaces game;
      // One surface serves the atlas and the main pass when either fits into the other's (the trace: 3840 x 2160 for both).
      const bool covers = width >= POOL && height >= POOL;
      if (pooled) {
        game.pool = texture_surface(D3DFMT_A8R8G8B8, POOL, POOL, D3DUSAGE_RENDERTARGET);
        game.pool_depth = texture_surface(INTZ, POOL, POOL, D3DUSAGE_DEPTHSTENCIL);
      }
      game.pre_pass = pooled ? game.pool : texture_surface(D3DFMT_A8R8G8B8, width, height, D3DUSAGE_RENDERTARGET);
      game.main_depth = pooled ? game.pool_depth : texture_surface(INTZ, width, height, D3DUSAGE_DEPTHSTENCIL);
      if (!pooled) {
        game.pool = covers ? game.pre_pass : texture_surface(D3DFMT_A8R8G8B8, POOL, POOL, D3DUSAGE_RENDERTARGET);
        game.pool_depth = covers ? game.main_depth : texture_surface(INTZ, POOL, POOL, D3DUSAGE_DEPTHSTENCIL);
      }
      game.main = texture_surface(D3DFMT_A2R10G10B10, width, height, D3DUSAGE_RENDERTARGET);
      game.shadow = texture_surface(D3DFMT_G16R16, POOL, POOL, D3DUSAGE_RENDERTARGET);
      ComPtr<IDirect3DSurface9> main_depth = game.main_depth;
      if (samples > 1) {
        const auto type = static_cast<D3DMULTISAMPLE_TYPE>(samples);
        REQUIRE(SUCCEEDED(host->CreateRenderTarget(width, height, D3DFMT_A2R10G10B10, type, 0, FALSE, game.main.ReleaseAndGetAddressOf(), nullptr)));
        REQUIRE(SUCCEEDED(host->CreateDepthStencilSurface(width, height, D3DFMT_D24S8, type, 0, FALSE, main_depth.ReleaseAndGetAddressOf(), nullptr)));
        REQUIRE(SUCCEEDED(host->CreateRenderTarget(POOL, POOL, D3DFMT_G16R16, D3DMULTISAMPLE_8_SAMPLES, 0, FALSE, game.shadow.ReleaseAndGetAddressOf(), nullptr)));
      }
      REQUIRE(SUCCEEDED(host->CreateDepthStencilSurface(POOL, POOL, D3DFMT_D24S8, D3DMULTISAMPLE_8_SAMPLES, 0, FALSE, game.shadow_depth.GetAddressOf(), nullptr)));
      game.reduced = texture_surface(D3DFMT_A8R8G8B8, width, height, D3DUSAGE_RENDERTARGET);
      game.back = texture_surface(D3DFMT_A16B16G16R16F, display_width, display_height, D3DUSAGE_RENDERTARGET);
      game.back_depth = texture_surface(INTZ, display_width, display_height, D3DUSAGE_DEPTHSTENCIL);
      for (const auto& depth : {game.pool_depth, game.main_depth, game.back_depth}) register_depth(depth);
      std::ranges::copy(VIEW_PROJECTION, state.vertex_constants.begin());
      const bool on_back_buffer = divider <= 1.0;
      const ComPtr<IDirect3DSurface9>& post_target = on_back_buffer ? game.back : game.reduced;
      // #131 has no depth of its own: the main pass's stays bound.
      const ComPtr<IDirect3DSurface9>& post_depth = on_back_buffer ? game.back_depth : main_depth;
      rays::state.objects = true;
      rays::state.replace_maps = 1.f;
      ruse::replay::state.previous_whole = true;

      std::string wrong;
      size_t jittered = 0;
      bool samples_by_shadow_map = false;
      bool scene_depth_kept = true;
      bool water_skipped = false;
      bool shadow_skipped = false;
      bool other_skipped = false;
      const auto frame = [&](int index, bool menu) {
        // The rays shown last frame, as Rays Replace Shadow Maps asks.
        rays::state.visibility_frame = state.frame - 1;
        const auto pass = [&](const char* name, const ComPtr<IDirect3DSurface9>& target, const ComPtr<IDirect3DSurface9>& depth, UINT pass_width,
                              UINT pass_height, bool scene, uint32_t shader = 0) {
          // The binds as ReShade reports them: the targets, the viewport D3D9 sets with them, the pass's own.
          D3DSURFACE_DESC desc = {};
          target->GetDesc(&desc);
          bridge::NoteTargets(handle(target), handle(depth));
          bridge::NoteViewport(0, 0, static_cast<float>(desc.Width), static_cast<float>(desc.Height));
          bridge::NoteViewport(0, 0, static_cast<float>(pass_width), static_cast<float>(pass_height));
          command_list.Bind(0, shader);
          const bool skipped = rays::SkipsShadowMapDraw(&command_list);
          if (index >= 2) {
            const std::string_view pass_name = name;
            (pass_name == "water" ? water_skipped : (pass_name == "shadow map" ? shadow_skipped : other_skipped)) |= skipped;
          }
          const bool taken = bridge::IsSceneDraw();
          bridge::OnDraw(&command_list, 0);
          if (index >= 1 && taken != scene) wrong += std::format(" {} {}", name, taken ? "taken" : "left");
          if (index >= 1 && (state.jittered_group >= 0) != (scene && anti_aliasing)) wrong += std::format(" {}'s jitter", name);
          if (state.jittered_group >= 0) ++jittered;
        };
        const auto post = [&](bool taken_there) {
          pass("post", post_target, post_depth, on_back_buffer ? display_width : width, on_back_buffer ? display_height : height, taken_there);
          bridge::OnFinalPost(&command_list, on_back_buffer, bridge::state.frame);
        };
        if (menu) {
          post(false);
          bridge::OnPresent(host);
          return;
        }
        const bool scenes = samples <= 1;
        pass("water", game.shadow, game.back_depth, 512, 512, false);
        pass("atlas", game.pool, game.pool_depth, POOL, POOL, false);
        pass("shadow map", game.shadow, game.shadow_depth, POOL, POOL, false, rays::SHADOW_MAP_SHADERS[0]);
        samples_by_shadow_map |= index == 0 && state.game_samples != 0;
        pass("pre-pass", game.pre_pass, game.main_depth, width, height, scenes);
        pass("camera pass", game.pre_pass, game.main_depth, width, height, scenes);
        {
          // addon.cpp's camera pass.
          const auto [x, y, pass_width, pass_height] = state.viewport;
          if (x == 0.f && y == 0.f && pass_width > 512.f && pass_width <= static_cast<float>(state.display_width)
              && pass_height <= static_cast<float>(state.display_height)) {
            ChangeRenderSize(host, static_cast<UINT>(pass_width), static_cast<UINT>(pass_height));
          }
          state.camera_valid = true;
          rays::OnCameraPass();
        }
        pass("main", game.main, main_depth, width, height, scenes);
        if (index >= 1 && scenes && anti_aliasing) scene_depth_kept &= state.scene_depth == handle(main_depth);
        // The bloom's shader hook comes after the bridge's draw event: this draw is judged before it.
        pass("bloom", game.pool, main_depth, width / 2, height / 2, false);
        if (anti_aliasing) {
          state.camera_valid = false;  // closes the scene and returns
          evaluate();
        }
        pass("feedback", game.pool, main_depth, width / 4, height / 4, false);
        // Without the anti-aliasing nothing closes the scene at the bloom; the post reads as a scene draw then, which nothing
        // takes (no jitter, no trace point after this frame's).
        post(!on_back_buffer && !anti_aliasing);
        pass("UI", game.back, game.back_depth, display_width, display_height, false);
        // As after a result: the next frame's scene draws take the jitter.
        state.ready = anti_aliasing;
        state.reset = false;
        bridge::OnPresent(host);
      };
      if (menu_first) frame(0, true);
      for (int index = 0; index < 4; ++index) frame(index, false);
      const bool size_right = state.width == width && state.height == height;
      const bool samples_right = samples <= 1 ? state.game_samples == 0 : (state.game_samples == static_cast<uint32_t>(samples) && !samples_by_shadow_map);
      const bool skips_right = !water_skipped && !other_skipped && shadow_skipped;
      const bool jitters_right = (jittered != 0) == (anti_aliasing && samples <= 1);
      const bool right = wrong.empty() && size_right && samples_right && skips_right && jitters_right && scene_depth_kept;
      rows_right += right ? 1 : 0;
      std::printf("T1 %ux%u / %.3f%s%s%s%s: scene %ux%u, samples %u, jittered draws %zu, the shadow map skipped %d, the water %d:%s\n", display_width,
                  display_height, divider, pooled ? " in 2048 surfaces" : "", anti_aliasing ? "" : ", ambient occlusion alone",
                  menu_first ? ", a menu frame first" : "", samples > 1 ? ", the game's anti-aliasing" : "", state.width, state.height, state.game_samples,
                  jittered, shadow_skipped, water_skipped, right ? " right" : (" WRONG" + wrong).c_str());
      CHECK(right);
      bridge::BiasSamplers(host, false);
    };
    for (const auto& [display_width, display_height] : {std::pair{3840u, 2160u}, std::pair{2560u, 1440u}, std::pair{1920u, 1080u}}) {
      for (const double divider : {1.0, 1.414, 1.73, 2.0}) {
        for (const bool pooled : {false, true}) play(display_width, display_height, divider, pooled, true, false, 1);
      }
    }
    play(3840, 2160, 2.0, true, false, false, 1);
    play(3840, 2160, 1.0, false, false, false, 1);
    play(3840, 2160, 2.0, true, true, true, 1);
    play(3840, 2160, 2.0, true, false, true, 1);
    play(3840, 2160, 1.0, false, true, false, 4);
    play(3840, 2160, 2.0, false, true, false, 4);
    std::printf("T1: %zu of %zu rows right\n", rows_right, rows);
    rays::state = rays::State{};
  }

  const auto make_shared = [&] {
    REQUIRE(bridge::MakeObjects(host, __bridge_quad, __bridge_prepare, __bridge_writeback));
  };

  // T2. The depth and the motion out of a pooled depth.
  ComPtr<IDirect3DPixelShader9> depth_copy;
  REQUIRE(SUCCEEDED(host->CreatePixelShader(reinterpret_cast<const DWORD*>(__ground_depth.data()), depth_copy.GetAddressOf())));
  const Matrix previous = ToDouble(ToFloat(Multiply(view_projection, {1, 0, 0, 60, 0, 1, 0, 20, 0, 0, 1, 0, 0, 0, 0, 1})));
  for (const auto& [width, height, pool_width, pool_height] :
       {std::array<UINT, 4>{HALF_WIDTH, HALF_HEIGHT, POOL, POOL}, {HALF_WIDTH, HALF_HEIGHT, HALF_WIDTH, HALF_HEIGHT}, {DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_WIDTH, DISPLAY_HEIGHT}}) {
    fresh(DISPLAY_WIDTH, DISPLAY_HEIGHT, width, height);
    make_shared();
    const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, pool_width, pool_height);
    const ComPtr<IDirect3DTexture9> target = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, pool_width, pool_height);
    const ComPtr<IDirect3DTexture9> scene = MakeTarget(host, D3DFMT_A2R10G10B10, D3DUSAGE_RENDERTARGET, width, height);
    REQUIRE(depth != nullptr && target != nullptr && scene != nullptr);
    draw_ground(Level(target.Get()), Level(depth.Get()), width, height, 0.f, 1.f, &VIEW_PROJECTION);
    std::array<float, 36> camera = state.camera;
    std::ranges::copy(ToFloat(previous), camera.begin());
    D3DSURFACE_DESC depth_size = {};
    depth->GetLevelDesc(0, &depth_size);
    const std::array<float, 44> constants = bridge::PrepareConstants(camera, width, height, 1.f, false, depth_size);
    const std::array<IDirect3DSurface9*, 3> inputs = {state.color.host_surface.Get(), state.depth.host_surface.Get(), state.motion.host_surface.Get()};
    const std::array<IDirect3DBaseTexture9*, 2> sources = {scene.Get(), depth.Get()};
    host->BeginScene();
    bridge::DrawQuad(host, inputs, state.prepare.Get(), sources, constants);
    host->EndScene();
    bridge::WaitHost(host);
    const std::vector<uint8_t> depths = ReadProxy(devices, state.depth.proxy.Get(), 4);
    const std::vector<uint8_t> motion = ReadProxy(devices, state.motion.proxy.Get(), 4);
    double worst_depth = 0;
    double worst_motion = 0;
    double worst_pixels = 0;
    size_t on_ground = 0;
    size_t off_wrong = 0;
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const size_t index = (static_cast<size_t>(y) * width) + x;
        const GroundHit hit = HitGround(inverse, ground, x, y, width, height);
        const float got = Float(depths, index);
        if (hit.inside > 0.01) {
          ++on_ground;
          const Vector clip = Transform(view_projection, hit.point);
          worst_depth = std::max(worst_depth, std::abs(got - (clip[2] / clip[3])));
        } else if (hit.inside < -0.01 && got != 1.f) {
          ++off_wrong;
        }
        const double ndc_x = (2.0 * (x + 0.5) / width) - 1.0;
        const double ndc_y = 1.0 - (2.0 * (y + 0.5) / height);
        const Vector last = Transform(previous, Unproject(inverse, ndc_x, ndc_y, got));
        const std::array<double, 2> expected = {-(ndc_x - (last[0] / last[3])) * 0.5 * width, (ndc_y - (last[1] / last[3])) * 0.5 * height};
        for (int axis = 0; axis < 2; ++axis) {
          const double error = std::abs(Half(motion, (index * 2) + axis) - expected[axis]);
          worst_motion = std::max(worst_motion, error / std::max(0.05, 1e-3 * std::abs(expected[axis])));
          worst_pixels = std::max(worst_pixels, error);
        }
      }
    }
    // The ground's copy (ray_tracing.hpp ShadeGround): the same depth.
    const std::array<IDirect3DSurface9*, 1> copied = {state.depth.host_surface.Get()};
    const std::array<IDirect3DBaseTexture9*, 1> copied_from = {depth.Get()};
    host->ColorFill(state.depth.host_surface.Get(), nullptr, 0);
    host->BeginScene();
    bridge::DrawQuad(host, copied, depth_copy.Get(), copied_from, std::span(constants).subspan(40, 4));
    host->EndScene();
    bridge::WaitHost(host);
    const bool same_copy = ReadProxy(devices, state.depth.proxy.Get(), 4) == depths;
    std::printf("T2 %ux%u in %ux%u: %zu ground pixels, depth worst %.2e, off the quad not 1: %zu, motion worst %.2f of allowed (%.4f px), the ground's copy the "
                "same %d\n",
                width, height, pool_width, pool_height, on_ground, worst_depth, off_wrong, worst_motion, worst_pixels, same_copy);
    CHECK(on_ground > static_cast<size_t>(width) * height / 40 && worst_depth < 1e-4 && off_wrong == 0 && worst_motion <= 1.0 && same_copy);
  }

  // T3. The jitter.
  {
    const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, POOL, POOL);
    const ComPtr<IDirect3DSurface9> depth_surface = Level(depth.Get());
    const ComPtr<IDirect3DTexture9> offsets = MakeTarget(host, D3DFMT_A32B32G32R32F, D3DUSAGE_RENDERTARGET, HALF_WIDTH, HALF_HEIGHT);
    REQUIRE(offsets != nullptr);
    fresh(DISPLAY_WIDTH, DISPLAY_HEIGHT, HALF_WIDTH, HALF_HEIGHT);
    register_depth(depth_surface);
    state.ready = true;
    state.reset = false;
    state.depth_stencil = handle(depth_surface);
    bridge::NoteViewport(0, 0, HALF_WIDTH, HALF_HEIGHT);
    std::ranges::copy(VIEW_PROJECTION, state.vertex_constants.begin());
    state.jitter = {0.3125f * 7.5f, -0.2f * 7.5f};  // tests.cpp 5's in parts of the frame
    bridge::OnDraw(&command_list, 0);
    host->SetRenderTarget(0, Level(offsets.Get()).Get());
    host->SetDepthStencilSurface(nullptr);
    host->SetRenderState(D3DRS_ZENABLE, FALSE);
    host->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
    DrawGround(host, ground_draw, jitter_ps.Get(), ground, nullptr, VIEW_PROJECTION);
    const std::vector<uint8_t> moved = ReadHost(host, Level(offsets.Get()).Get(), 16);
    const double offset_x = 2.0 * state.jitter[0] / HALF_WIDTH;
    const double offset_y = -2.0 * state.jitter[1] / HALF_HEIGHT;
    double worst = 0;
    size_t covered = 0;
    for (size_t index = 0; index < static_cast<size_t>(HALF_WIDTH) * HALF_HEIGHT; ++index) {
      if (Float(moved, (index * 4) + 3) != 1.f) continue;
      ++covered;
      worst = std::max({worst, std::abs((Float(moved, index * 4) - offset_x) / offset_x), std::abs((Float(moved, (index * 4) + 1) - offset_y) / offset_y)});
    }
    std::printf("T3 jitter at %ux%u: %zu pixels, worst %.2e of the offset\n", HALF_WIDTH, HALF_HEIGHT, covered, worst);
    CHECK(covered > 50000 && worst < 0.01);
    for (const auto& [width, height, phases] : {std::array<UINT, 3>{DISPLAY_WIDTH, DISPLAY_HEIGHT, 8}, {HALF_WIDTH, HALF_HEIGHT, 32}}) {
      state.width = width;
      state.height = height;
      std::set<std::array<float, 2>> places;
      std::array<double, 2> sum = {};
      bool inside = true;
      for (int frame = 0; frame < 64; ++frame) {
        bridge::OnPresent(host);
        places.insert(state.jitter);
        for (int axis = 0; axis < 2; ++axis) {
          sum[axis] += state.jitter[axis] / 64;
          inside &= std::abs(state.jitter[axis]) <= 0.5f;
        }
      }
      std::printf("T3 at %ux%u: %zu jitter positions, their mean (%.3f, %.3f)\n", width, height, places.size(), sum[0], sum[1]);
      CHECK(places.size() == phases && inside && std::abs(sum[0]) < 0.1 && std::abs(sum[1]) < 0.1);
    }
    bridge::BiasSamplers(host, false);
  }

  // The GPU's milliseconds of `work`, the mean of 32.
  const auto cost = [&](const char* name, const auto& work) {
    constexpr int REPEATS = 32;
    ComPtr<IDirect3DQuery9> disjoint;
    ComPtr<IDirect3DQuery9> frequency;
    std::array<ComPtr<IDirect3DQuery9>, 2> stamps;
    host->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, disjoint.GetAddressOf());
    host->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, frequency.GetAddressOf());
    for (auto& stamp : stamps) host->CreateQuery(D3DQUERYTYPE_TIMESTAMP, stamp.GetAddressOf());
    host->BeginScene();
    disjoint->Issue(D3DISSUE_BEGIN);
    stamps[0]->Issue(D3DISSUE_END);
    for (int index = 0; index < REPEATS; ++index) work();
    stamps[1]->Issue(D3DISSUE_END);
    frequency->Issue(D3DISSUE_END);
    disjoint->Issue(D3DISSUE_END);
    host->EndScene();
    BOOL changed = TRUE;
    std::array<UINT64, 2> ticks = {};
    UINT64 rate = 1;
    while (disjoint->GetData(&changed, sizeof(changed), D3DGETDATA_FLUSH) == S_FALSE) Sleep(1);
    frequency->GetData(&rate, sizeof(rate), D3DGETDATA_FLUSH);
    for (size_t index = 0; index < stamps.size(); ++index) stamps[index]->GetData(&ticks[index], sizeof(UINT64), D3DGETDATA_FLUSH);
    std::printf("cost %s: %.4f ms%s\n", name, 1000.0 * static_cast<double>(ticks[1] - ticks[0]) / static_cast<double>(rate) / REPEATS, changed ? " (the clock changed)" : "");
  };

  // T4. The upscaler.
  if (!twattila::dlaa_bridge::HelperInstalled()) {
    std::printf("T4: no renodx-tw-dlaa64.exe beside the test: skipped\n");
  } else {
    constexpr float BACKGROUND = 0.2f;
    constexpr float FOREGROUND = 0.8f;
    const ComPtr<IDirect3DTexture9> whole = MakeTarget(host, D3DFMT_A2R10G10B10, D3DUSAGE_RENDERTARGET, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    const ComPtr<IDirect3DTexture9> whole_depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    draw_ground(Level(whole.Get()), Level(whole_depth.Get()), DISPLAY_WIDTH, DISPLAY_HEIGHT, BACKGROUND, FOREGROUND, &VIEW_PROJECTION);
    const std::vector<uint8_t> drawn = ReadHost(host, Level(whole.Get()).Get(), 4);
    const auto red = [](const std::vector<uint8_t>& pixels, size_t index) {
      uint32_t pixel = 0;
      std::memcpy(&pixel, pixels.data() + (index * 4), 4);
      return static_cast<int>(Codes(pixel, D3DFMT_A2R10G10B10)[0]);
    };
    // Flat: one tone in the 13 x 13 display pixels around it (3 render pixels each way).
    std::vector<uint8_t> flat(static_cast<size_t>(DISPLAY_WIDTH) * DISPLAY_HEIGHT);
    {
      constexpr int REACH = 6;
      std::vector<uint8_t> across(flat.size());
      std::vector<int> tone(flat.size());
      for (size_t index = 0; index < tone.size(); ++index) tone[index] = red(drawn, index);
      for (int y = 0; y < static_cast<int>(DISPLAY_HEIGHT); ++y) {
        const int* line = tone.data() + (static_cast<size_t>(y) * DISPLAY_WIDTH);
        int run = 0;
        for (int x = 0; x < static_cast<int>(DISPLAY_WIDTH); ++x) {
          run = (x > 0 && line[x] == line[x - 1]) ? run + 1 : 1;
          if (run > 2 * REACH) across[(static_cast<size_t>(y) * DISPLAY_WIDTH) + x - REACH] = 1;
        }
      }
      for (size_t x = 0; x < DISPLAY_WIDTH; ++x) {
        int run = 0;
        for (size_t y = 0; y < DISPLAY_HEIGHT; ++y) {
          const size_t index = (y * DISPLAY_WIDTH) + x;
          run = (across[index] == 0) ? 0 : ((run > 0 && tone[index] == tone[index - DISPLAY_WIDTH]) ? run + 1 : 1);
          if (run > 2 * REACH) flat[index - (REACH * DISPLAY_WIDTH)] = 1;
        }
      }
    }
    struct Mode {
      bool upscales;
      uint32_t preset;  // DLSS's
      bool keeps_tones;
    };
    std::vector<Mode> modes = {{.upscales = true, .preset = twattila::upscaler_feed::PRESET_K, .keeps_tones = true},
                               {.upscales = false, .preset = bridge::State{}.dlss_preset, .keeps_tones = true}};
    if (upscaler == "dlss") {
      for (const uint32_t preset : {twattila::upscaler_feed::PRESET_L, twattila::upscaler_feed::PRESET_M}) {
        modes.push_back({.upscales = true, .preset = preset, .keeps_tones = false});
      }
    }
    for (const auto& [upscales, preset, keeps_tones] : modes) {
      const UINT width = upscales ? HALF_WIDTH : DISPLAY_WIDTH;
      const UINT height = upscales ? HALF_HEIGHT : DISPLAY_HEIGHT;
      fresh(DISPLAY_WIDTH, DISPLAY_HEIGHT, width, height);
      state.dlss_preset = preset;
      const ComPtr<IDirect3DTexture9> scene = MakeTarget(host, D3DFMT_A2R10G10B10, D3DUSAGE_RENDERTARGET, width, height);
      // The main pass's own depth is the pool's (at 100 % of 3840 x 2160 exactly the screen's size).
      const UINT pool_width = upscales ? POOL : DISPLAY_WIDTH;
      const UINT pool_height = upscales ? POOL : DISPLAY_HEIGHT;
      const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, pool_width, pool_height);
      const ComPtr<IDirect3DSurface9> depth_surface = Level(depth.Get());
      const ComPtr<IDirect3DTexture9> pool = MakeTarget(host, D3DFMT_A2R10G10B10, D3DUSAGE_RENDERTARGET, pool_width, pool_height);
      register_depth(depth_surface);
      const RECT part = {0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
      const ULONGLONG started = GetTickCount64();
      int waited = 0;
      int evaluated = 0;
      int missed = 0;
      while (evaluated + missed < 40 && GetTickCount64() - started < 20000) {
        bridge::OnPresent(host);
        host->SetVertexShaderConstantF(0, VIEW_PROJECTION.data(), 4);
        std::ranges::copy(VIEW_PROJECTION, state.vertex_constants.begin());
        state.depth_stencil = handle(depth_surface);
        bridge::NoteViewport(0, 0, static_cast<float>(width), static_cast<float>(height));
        bridge::OnDraw(&command_list, 0);
        draw_ground(Level(pool.Get()), depth_surface, width, height, BACKGROUND, FOREGROUND, nullptr);
        host->StretchRect(Level(pool.Get()).Get(), &part, Level(scene.Get()).Get(), nullptr, D3DTEXF_NONE);  // the game's resolve
        state.pixel_texture_0 = handle(scene);
        host->BeginScene();
        evaluate();
        host->EndScene();
        if (!state.reset) {
          ++evaluated;
          CHECK((state.upscaled_frame == state.frame) == upscales && (state.display_scene != nullptr) == upscales);
        } else if (evaluated > 0) {
          ++missed;
        } else {
          ++waited;
          Sleep(10);
        }
      }
      std::printf("T4 %s %ux%u -> %ux%u: first result after %d frames (%llu ms), then %d evaluated, %d missed; %s\n", upscaler.c_str(), width, height,
                  DISPLAY_WIDTH, DISPLAY_HEIGHT, waited, GetTickCount64() - started, evaluated, missed, twattila::dlaa_bridge::bridge.status.c_str());
      CHECK(evaluated == 40 && missed == 0);
      CHECK(twattila::dlaa_bridge::bridge.width == DISPLAY_WIDTH && twattila::dlaa_bridge::bridge.shared != nullptr
            && twattila::dlaa_bridge::bridge.shared->width == width && twattila::dlaa_bridge::bridge.shared->output_width == DISPLAY_WIDTH);
      const std::vector<uint8_t> reduced = ReadHost(host, Level(scene.Get()).Get(), 4);
      const std::vector<uint8_t> result = upscales ? ReadHost(host, Level(state.display_scene.Get()).Get(), 4) : reduced;
      size_t flat_count = 0;
      size_t flat_kept = 0;
      std::array<double, 2> error_sum = {};  // the background's, the foreground's
      std::array<size_t, 2> tone_count = {};
      for (size_t index = 0; index < flat.size(); ++index) {
        if (flat[index] == 0) continue;
        ++flat_count;
        const size_t tone = red(drawn, index) > 512 ? 1 : 0;
        ++tone_count[tone];
        error_sum[tone] += red(result, index) - red(drawn, index);
        flat_kept += std::abs(red(result, index) - red(drawn, index)) <= 3 ? 1 : 0;
      }
      double worst_mean = 0;
      if (upscales) {
        for (size_t y = 0; y < height; ++y) {
          for (size_t x = 0; x < width; ++x) {
            const size_t at = (2 * y * DISPLAY_WIDTH) + (2 * x);
            const double mean = (red(result, at) + red(result, at + 1) + red(result, at + DISPLAY_WIDTH) + red(result, at + DISPLAY_WIDTH + 1)) / 4.0;
            worst_mean = std::max(worst_mean, std::abs(mean - red(reduced, (y * width) + x)));
          }
        }
      }
      std::printf("T4 %s%s: flat %zu (within 3 codes %.2f %%; the dark tone off by %.2f codes in the mean, the bright one by %.2f), the small scene off "
                  "the result's 2 x 2 mean by %.2f codes at most\n",
                  upscaler.c_str(), upscaler == "dlss" ? std::format(" preset {}", preset).c_str() : "", flat_count,
                  100.0 * static_cast<double>(flat_kept) / static_cast<double>(flat_count), error_sum[0] / static_cast<double>(tone_count[0]),
                  error_sum[1] / static_cast<double>(tone_count[1]), worst_mean);
      CHECK(flat_count > flat.size() / 2 && tone_count[1] > 1000000 && worst_mean <= 1.0);
      CHECK(!keeps_tones || flat_kept >= flat_count * 99 / 100);
      if (upscales && keeps_tones) {
        const std::array<float, 44> constants = bridge::PrepareConstants(state.camera, width, height, 1.f, false, {.Width = POOL, .Height = POOL});
        const std::array<IDirect3DSurface9*, 3> inputs = {state.color.host_surface.Get(), state.depth.host_surface.Get(), state.motion.host_surface.Get()};
        const std::array<IDirect3DBaseTexture9*, 2> sources = {scene.Get(), depth.Get()};
        cost("prepare 1920x1080", [&] { bridge::DrawQuad(host, inputs, state.prepare.Get(), sources, constants); });
        const ComPtr<IDirect3DSurface9> kept = Level(state.display_scene.Get());
        const std::array<IDirect3DSurface9*, 1> back = {kept.Get()};
        const std::array<IDirect3DBaseTexture9*, 1> output = {state.output.host.Get()};
        cost("write-back 3840x2160", [&] { bridge::DrawQuad(host, back, state.writeback.Get(), output, constants); });
        const ComPtr<IDirect3DSurface9> scene_surface = Level(scene.Get());
        cost("scale down to 1920x1080", [&] { host->StretchRect(kept.Get(), nullptr, scene_surface.Get(), nullptr, D3DTEXF_LINEAR); });
      }
      bridge::BiasSamplers(host, false);
    }
  }

  // T5. The final picture.
  {
    const ComPtr<IDirect3DPixelShader9> post_ps = pixel_shader(POST_PS);
    const std::vector<uint8_t> post_code = ReadFile(census + R"(\0x52CEF0A9.vs_3_0.cso)");
    REQUIRE(!post_code.empty());
    ComPtr<IDirect3DVertexShader9> post_vs;
    REQUIRE(SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(post_code.data()), post_vs.GetAddressOf())));
    constexpr uint32_t POST_VS = 0x52CEF0A9u;
    constexpr std::array<D3DVERTEXELEMENT9, 3> LAYOUT = {{{0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
                                                          {0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
                                                          D3DDECL_END()}};
    ComPtr<IDirect3DVertexDeclaration9> layout;
    REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(LAYOUT.data(), layout.GetAddressOf())));
    const ComPtr<IDirect3DTexture9> scene = MakeTarget(host, D3DFMT_A2R10G10B10, D3DUSAGE_RENDERTARGET, HALF_WIDTH, HALF_HEIGHT);
    const ComPtr<IDirect3DTexture9> upscaled = MakeTarget(host, D3DFMT_A2R10G10B10, D3DUSAGE_RENDERTARGET, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    const ComPtr<IDirect3DTexture9> bloom = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, HALF_WIDTH / 4, HALF_HEIGHT / 4);
    const ComPtr<IDirect3DTexture9> game_target = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, POOL, POOL);
    const ComPtr<IDirect3DTexture9> resolved = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, HALF_WIDTH, HALF_HEIGHT);
    const ComPtr<IDirect3DTexture9> back = MakeTarget(host, D3DFMT_A16B16G16R16F, D3DUSAGE_RENDERTARGET, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, D3DFMT_D24S8, D3DUSAGE_DEPTHSTENCIL, POOL, POOL);
    REQUIRE(scene != nullptr && upscaled != nullptr && bloom != nullptr && game_target != nullptr && resolved != nullptr && back != nullptr && depth != nullptr);
    host->ColorFill(Level(scene.Get()).Get(), nullptr, D3DCOLOR_COLORVALUE(1.f, 1.f, 1.f, 1.f));
    host->ColorFill(Level(upscaled.Get()).Get(), nullptr, 0xFF000000u);
    const ComPtr<IDirect3DSurface9> back_surface = Level(back.Get());
    // The game's post into its small target, as the shader mod draws it, `on_drawn` after it.
    const auto post = [&](UINT viewport_width, UINT viewport_height, bool on_back_buffer) {
      host->SetRenderTarget(0, on_back_buffer ? back_surface.Get() : Level(game_target.Get()).Get());
      host->SetDepthStencilSurface(on_back_buffer ? nullptr : Level(depth.Get()).Get());
      top_left(viewport_width, viewport_height);
      host->SetRenderState(D3DRS_ZENABLE, FALSE);
      host->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
      host->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
      host->SetVertexShader(post_vs.Get());
      host->SetPixelShader(post_ps.Get());
      host->SetVertexDeclaration(layout.Get());
      host->SetTexture(0, scene.Get());
      host->SetTexture(1, bloom.Get());
      const std::array<float, 8> vertex_constants = {0, 0, 0, 0, -1.f / static_cast<float>(viewport_width), 1.f / static_cast<float>(viewport_height), 0, 0};
      host->SetVertexShaderConstantF(0, vertex_constants.data(), 2);
      const std::array<float, 4> scale = {2, 0, 0, 0};
      host->SetPixelShaderConstantF(0, scale.data(), 1);
      constexpr std::array<float, 24> STRIP = {-1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 1, 0, -1, -1, 0, 1, 0, 1, 1, -1, 0, 1, 1, 1};
      host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, STRIP.data(), 6 * sizeof(float));
      command_list.Bind(POST_VS);
    };
    // The back buffer's copy: `value` in red and each pixel's own uv, everywhere.
    const auto picture_right = [&](float value) {
      const std::vector<uint8_t> pixels = ReadHost(host, back_surface.Get(), 8);
      size_t wrong = 0;
      for (UINT y = 0; y < DISPLAY_HEIGHT; ++y) {
        for (UINT x = 0; x < DISPLAY_WIDTH; ++x) {
          const size_t index = ((static_cast<size_t>(y) * DISPLAY_WIDTH) + x) * 4;
          // Within half a pixel and the half float's step.
          const bool right = Half(pixels, index) == value && std::abs(Half(pixels, index + 1) - ((x + 0.5) / DISPLAY_WIDTH)) < (0.5 / DISPLAY_WIDTH) + 5e-4
                             && std::abs(Half(pixels, index + 2) - ((y + 0.5) / DISPLAY_HEIGHT)) < (0.5 / DISPLAY_HEIGHT) + 5e-4;
          wrong += right ? 0 : 1;
        }
      }
      return wrong;
    };
    const auto clear_back = [&] { host->ColorFill(back_surface.Get(), nullptr, 0); };
    struct Row {
      const char* name;
      UINT viewport_width;
      UINT viewport_height;
      bool bridge;    // the helper's bridge on
      bool upscaled;  // a result this frame
    };
    for (const Row& row : {Row{"the game's scene", HALF_WIDTH, HALF_HEIGHT, true, false}, Row{"the whole surface's viewport", POOL, POOL, true, false},
                           Row{"no helper", HALF_WIDTH, HALF_HEIGHT, false, false}, Row{"the upscaler's result", HALF_WIDTH, HALF_HEIGHT, true, true}}) {
      fresh(DISPLAY_WIDTH, DISPLAY_HEIGHT, HALF_WIDTH, HALF_HEIGHT);
      state.enabled = row.bridge;
      state.ready = row.bridge;
      twattila::frame_generation::Update({.multiplier = row.bridge ? 2u : 0u});
      state.frame = 7;
      if (row.upscaled) {
        state.display_scene = upscaled;
        state.upscaled_scene = handle(scene);
        state.upscaled_frame = state.frame;
        host->ColorFill(Level(upscaled.Get()).Get(), nullptr, D3DCOLOR_COLORVALUE(1.f, 1.f, 1.f, 1.f));
        host->ColorFill(Level(scene.Get()).Get(), nullptr, 0xFF000000u);
      }
      clear_back();
      host->BeginScene();
      // A frame that never saw the back buffer: the game's own way, nothing drawn.
      post(row.viewport_width, row.viewport_height, false);
      bridge::OnFinalPostDrawn(&command_list, false, POST_VS);
      CHECK(state.skip_copy[0] == 0 && !state.post_surface);
      state.display_target = back_surface;
      bridge::OnFinalPostDrawn(&command_list, false, 0x12345678u);  // a post with another vertex shader
      CHECK(state.skip_copy[0] == 0);
      const std::vector<uint32_t> before = pure ? std::vector<uint32_t>{} : DeviceState(host);
      bridge::OnFinalPostDrawn(&command_list, false, POST_VS);
      const bool state_kept = pure || DeviceState(host) == before;
      host->EndScene();
      const size_t wrong = picture_right(2.f);
      // The game's copy (its small picture, resolved), after another texture's draw and before the UI's.
      bool other_kept = true;
      for (IDirect3DTexture9* other : {bloom.Get(), scene.Get()}) {
        host->SetTexture(0, other);
        other_kept &= !bridge::SkipsCopy(host);
      }
      bridge::KeepHudless(host);  // the copy's draw event
      host->SetTexture(0, resolved.Get());
      const bool copy_skipped = state.skip_copy == std::array<UINT, 2>{HALF_WIDTH, HALF_HEIGHT} && bridge::SkipsCopy(host);
      const bool next_kept = state.skip_copy[0] == 0;
      bool hudless_same = true;
      if (row.bridge) {
        hudless_same = state.hudless.host_surface != nullptr && state.hudless_frame == state.frame && !state.hudless_failed
                       && ReadHost(host, state.hudless.host_surface.Get(), 8) == ReadHost(host, back_surface.Get(), 8);
      } else {
        hudless_same = state.hudless.host_surface == nullptr;
      }
      std::printf("T5 %s: %zu pixels wrong, the device's state kept %s, the copy skipped %d, other draws kept %d, the next %d, the HUD-less image %d\n", row.name,
                  wrong, pure ? "- (pure)" : (state_kept ? "1" : "0"), copy_skipped, other_kept, next_kept, hudless_same);
      CHECK(wrong == 0 && state_kept && copy_skipped && other_kept && next_kept && hudless_same);
      bridge::OnPresent(host);
      CHECK(!state.redirect_failed);
      if (row.upscaled) {
        cost("the post once more", [&] {
          state.upscaled_frame = state.frame;
          bridge::OnFinalPostDrawn(&command_list, false, POST_VS);
        });
        // A frame whose copy never came: the game's way from then on.
        bridge::OnPresent(host);
        CHECK(state.redirect_failed && state.skip_copy[0] == 0);
        clear_back();
        host->BeginScene();
        post(row.viewport_width, row.viewport_height, false);
        bridge::OnFinalPostDrawn(&command_list, false, POST_VS);
        host->EndScene();
        CHECK(state.skip_copy[0] == 0 && picture_right(2.f) == static_cast<size_t>(DISPLAY_WIDTH) * DISPLAY_HEIGHT);
      }
    }
    // 100 %: the post is on the back buffer, nothing after it.
    fresh(DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    state.ready = true;
    state.display_target = back_surface;
    host->ColorFill(Level(scene.Get()).Get(), nullptr, D3DCOLOR_COLORVALUE(1.f, 1.f, 1.f, 1.f));
    clear_back();
    host->BeginScene();
    post(DISPLAY_WIDTH, DISPLAY_HEIGHT, true);
    host->EndScene();
    const std::vector<uint8_t> once = ReadHost(host, back_surface.Get(), 8);
    host->BeginScene();
    const std::vector<uint32_t> before = pure ? std::vector<uint32_t>{} : DeviceState(host);
    bridge::OnFinalPostDrawn(&command_list, true, POST_VS);
    const bool untouched = (pure || DeviceState(host) == before) && state.skip_copy[0] == 0 && state.post_layout == nullptr;
    host->EndScene();
    const bool same = ReadHost(host, back_surface.Get(), 8) == once;
    std::printf("T5 at 100 %%: nothing drawn or set %d, the same picture %d (%zu pixels wrong)\n", untouched, same, picture_right(2.f));
    CHECK(untouched && same && picture_right(2.f) == 0);
    twattila::frame_generation::Update({});
    host->SetRenderTarget(0, back_surface.Get());
    host->SetDepthStencilSurface(nullptr);
    for (const DWORD sampler : {0u, 1u}) host->SetTexture(sampler, nullptr);
  }

  // T6. The texture bias, as the device gets it.
  {
    const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, 1024, 1024);
    const ComPtr<IDirect3DSurface9> depth_surface = Level(depth.Get());
    host->SetSamplerState(3, D3DSAMP_MIPMAPLODBIAS, std::bit_cast<DWORD>(-0.5f));
    DWORD answered = 0;
    const HRESULT asked = host->GetSamplerState(3, D3DSAMP_MIPMAPLODBIAS, &answered);
    std::printf("T6: GetSamplerState on this device: 0x%08lX, %.2f (set to -0.50)\n", asked, std::bit_cast<float>(answered));
    host->SetSamplerState(3, D3DSAMP_MIPMAPLODBIAS, 0);
    for (const auto& [name, chosen] : {std::pair{"DLSS", twattila::dlaa_bridge::UPSCALER_DLSS}, std::pair{"FSR", twattila::dlaa_bridge::UPSCALER_FSR},
                                       std::pair{"XeSS", twattila::dlaa_bridge::UPSCALER_XESS}}) {
      for (const bool upscales : {true, false}) {
        fresh(DISPLAY_WIDTH, DISPLAY_HEIGHT, upscales ? HALF_WIDTH : DISPLAY_WIDTH, upscales ? HALF_HEIGHT : DISPLAY_HEIGHT);
        state.upscaler = chosen;
        register_depth(depth_surface);
        state.depth_stencil = handle(depth_surface);
        state.ready = true;
        state.reset = false;
        state.sampler_hook = true;
        bias_set = {};
        renodx::utils::vtable::Slot<SetSamplerStateFn> slot = {
            .object = host, .index = 69u, .original = &original_set_sampler_state, .replacement = &SetNativeSamplerState};
        renodx::utils::vtable::Install(&slot);
        device_set_sampler_state = std::exchange(original_set_sampler_state, &RecordSamplerState);
        const auto game_sets = [&](DWORD sampler, float bias) { host->SetSamplerState(sampler, D3DSAMP_MIPMAPLODBIAS, std::bit_cast<DWORD>(bias)); };
        const auto draw = [&](bool scene) {
          bridge::NoteViewport(0, 0, scene ? static_cast<float>(state.width) : 100.f, static_cast<float>(state.height));
          bridge::OnDraw(&command_list, 0);
        };
        const float bias = (upscales ? -1.f : 0.f) - (chosen == twattila::dlaa_bridge::UPSCALER_XESS ? 0.f : 1.f);
        game_sets(3, -0.5f);  // before the scene's draws
        game_sets(13, -0.25f);
        const bool unbiased = bias_set[3] == -0.5f;
        draw(true);
        const bool biased = bias_set[0] == bias && bias_set[3] == -0.5f + bias && bias_set[12] == bias && bias_set[13] == -0.25f;
        game_sets(4, -0.5f);  // between them
        game_sets(3, 0.f);
        const bool followed = bias_set[4] == -0.5f + bias && bias_set[3] == bias;
        draw(false);
        const bool restored = bias_set[0] == 0.f && bias_set[3] == 0.f && bias_set[4] == -0.5f && bias_set[12] == 0.f && bias_set[13] == -0.25f;
        std::printf("T6 %s at %u %%: %.2f over the game's own; before %d, the scene's draws %d, set between them %d, after them %d\n", name,
                    upscales ? 50 : 100, bias, unbiased, biased, followed, restored);
        CHECK(unbiased && biased && followed && restored);
        for (const DWORD sampler : {3u, 4u, 13u}) game_sets(sampler, 0.f);
        original_set_sampler_state = device_set_sampler_state;
        renodx::utils::vtable::Uninstall(&slot);
        state.sampler_hook = false;
      }
    }
    CHECK(CountLogged("texture bias") == 5);  // each fresh start once, none for XeSS at 100 %
  }

  // T7. The size changed and back.
  {
    fresh(DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    state.enabled = false;  // the ambient occlusion alone: no helper
    rays::state = rays::State{};
    rays::state.vbao = true;
    const ComPtr<IDirect3DTexture9> depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    const ComPtr<IDirect3DSurface9> depth_surface = Level(depth.Get());
    const ComPtr<IDirect3DTexture9> pre_pass = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    register_depth(depth_surface);
    const auto occlusion = [&](UINT width, UINT height) {
      const ComPtr<IDirect3DTexture9> mask = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, width, height);
      ChangeRenderSize(host, width, height);
      state.camera_valid = true;
      draw_ground(Level(pre_pass.Get()), depth_surface, width, height, 0.f, 1.f, &VIEW_PROJECTION);
      rays::state.prepass_depth = handle(depth_surface);
      rays::state.ground_mask = handle(mask);
      host->BeginScene();
      const bool shaded = rays::ShadeGround(&command_list);
      host->EndScene();
      CHECK(shaded && rays::state.occlusion.host != nullptr);
      D3DSURFACE_DESC desc = {};
      rays::state.occlusion.host->GetLevelDesc(0, &desc);
      CHECK(desc.Width == width && desc.Height == height);
      return ReadHost(host, rays::state.occlusion.host_surface.Get(), 4);
    };
    const size_t lines = CountLogged("Render size");
    const std::vector<uint8_t> whole = occlusion(DISPLAY_WIDTH, DISPLAY_HEIGHT);
    const std::vector<uint8_t> reduced = occlusion(HALF_WIDTH, HALF_HEIGHT);
    ChangeRenderSize(host, HALF_WIDTH, HALF_HEIGHT);  // the same size: nothing
    CHECK(state.output.host != nullptr && rays::state.occlusion.host != nullptr);
    const std::vector<uint8_t> again = occlusion(DISPLAY_WIDTH, DISPLAY_HEIGHT);
    const auto mean = [](const std::vector<uint8_t>& pixels) {
      double sum = 0;
      for (size_t index = 0; index < pixels.size() / 4; ++index) sum += Float(pixels, index);
      return sum / static_cast<double>(pixels.size() / 4);
    };
    std::printf("T7: ambient occlusion's mean %.5f at %ux%u, %.5f at %ux%u, back at the first size the same %d; %zu lines\n", mean(whole), DISPLAY_WIDTH,
                DISPLAY_HEIGHT, mean(reduced), HALF_WIDTH, HALF_HEIGHT, whole == again, CountLogged("Render size") - lines);
    CHECK(whole == again && std::abs(mean(whole) - mean(reduced)) < 0.005 && CountLogged("Render size") - lines == 2);
    // A change in the middle of a frame: no jitter told for draws that had none, nothing of the old size left.
    state.enabled = true;
    state.reset = false;
    state.jitter = {0.25f, 0.25f};
    ChangeRenderSize(host, HALF_WIDTH, HALF_HEIGHT);
    CHECK(state.jitter == (std::array<float, 2>{}) && state.reset && !state.ready && state.display_scene == nullptr && state.color.host == nullptr
          && rays::state.occlusion.host == nullptr);
    rays::state = rays::State{};
  }

  std::printf("%s: %d failures\n", failures == 0 ? "ALL OK" : "FAILED", failures);
  state = bridge::State{};
  return failures == 0 ? 0 : 1;
}
