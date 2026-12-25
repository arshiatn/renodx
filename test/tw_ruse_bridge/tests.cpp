// R.U.S.E.'s D3D9 bridge (src/games/ruse/bridge.hpp) on the GPU: a D3D9Ex and a D3D11 device on one adapter, the addon's
// own bridge shaders (build\ruse.include: build renodx-ruse.addon64 first), the census VS 0xF01502EA (the ground
// pre-pass's; argv[1] the census cso folder) and the B0 trace's constants (u1_trace_200820, trace2 3654: the camera pass's
// c0-c8, the ground VS's c0-c12; trace_camera.h) at the trace's frame, 3840 x 2160 (R-631; the scene laid out at
// 256 x 144 before: its positions x 15, its pixel counts x 225).
// H1 (no helper):
// 1. Shared pairs: the four textures made by D3D9Ex (a KMT handle) and opened by D3D11; prepare (D3D9) writes colour /
//    depth / motion that D3D11 reads, D3D11 writes the output that writeback (D3D9) reads.
// 2. INTZ: the ground quad drawn by the census VS into an INTZ depth; prepare's depth (oC1, R32F) read on D3D11 = the
//    CPU's z / w of that plane at each pixel's D3D9 centre (worst 1e-4), 1 (cleared) off the quad.
// 3. 10-bit round trip: every code of the resolved scene (A2R10G10B10 and A2B10G10R10, those that render) through
//    prepare (pow(code x HDRParam, 2.2) in RGBA16F, relative 2e-3) and writeback (output = colour) back exactly, HDRParam
//    1 / 2 / 4.
// 4. Motion: prepare's camera motion from that depth (the inverse view-projection and a previous one with the camera
//    moved, composed into c0-c3 by the add-on's ClipToPreviousClip) against the CPU's reprojection of the same depth
//    through both matrices in doubles (worst 0.05 px, or 0.3%); with the game's velocity
//    (s2 .yz, c9.w 1): an object's patch takes its own, the rest the camera's.
// 5. Jitter: OnDraw on a scene draw (its INTZ depth registered as ReShade's init_resource_view reports it: the bound
//    level-0 surface, not the texture) writes rows 0 / 1 of c0-c3 + offset x row 3 (read back from the device), the census
//    VS drawn with them moves clip.xy by offset x clip.w (worst 1% of the offset: 256 x 144's offset in parts of the frame,
//    4.7 / -3 px here; 14% of a 0.3125 px one, the VS's float clip math), the next non-scene draw gets the game's
//    c0-c3 back bit for bit.
// 6. GT-VBAO (ray_tracing.hpp ShadeGround with the Screen-Space Ground Ambient Occlusion row alone: no helper, the
//    anti-aliasing off): the ground quad and a plateau 1,000 units over its middle into the INTZ depth; the occlusion the
//    terrain shaders read (the shared R32F, read back on D3D9) near 1 on open ground (mean over 0.95: seen at the trace
//    camera's 13.6 degree pitch about one sector of 32 at the horizon goes, 0.969 at 256 x 144, 0.978 at 4K; 0.9975
//    facing the camera), darker on the ground beside the plateau on screen; within one sector's share (1 / 128) at 99% of
//    the pixels of the formula in double precision (vbao_reference.hpp: a grid of 576 and as many beside the plateau), and
//    over the whole frame of a second, unoptimized and strict build of the shader's source; that source with a fault
//    planted (no thickness, one side of each slice, three slices) misses the formula; released as at a D3D9 Reset and made again: the same occlusion. Then Bend's screen-space ground shadows (no helper) with a low
//    sun: open ground lit; the plateau's shadow 80 % shadowed, little beside it (at 256 x 144 the floating sheet was no
//    caster for its march, 2-3 of 1,294 pixels; at 4K its steps find it: 256,365 of 291,530, RTX 5090 2026-12-01).
// 6b. The screen-space rows over O1's start depth (and H3's O1 reprojection on the GPU): the pre-pass's depth holds the
//    ground alone (the game draws units, trees and buildings in the main pass), the plateau is only in the main depth
//    the bridge's prepare pass writes at the bloom (OnBloom keeps it). The next frame, from a camera moved 500 units:
//    the start depth holds the plateau where the CPU projects it (95% of its inner pixels nearer its depth than the
//    ground's: the forward scatter leaves cracks that keep the ground's) and the ground elsewhere (99%); GT-VBAO darker
//    beside it, Bend's shadow 85 % shadowed (0 of it before, 255,096 of 274,210 after at 4K). The frame before (the
//    ground's depth alone, every frame before this change) hasn't: the control. Then the Ground Debug View over a
//    frame-sized target: the occlusion and the visibility exactly, magenta for the mask (not copied this frame).
// 6c. Bend over solid casters (BENDBOX_VS: world positions through c0-c3): a building (half the ground's width, 10 m
//    tall) and a tank (6 x 3 x 3 m) standing on the ground, the low sun over +x. Ground pixels whose way to the sun
//    crosses a box shrunk by a quarter of its smallest side (1.5 m at most) are its shadow, those missing it grown by
//    1.5 m lit; Bend's visibility < 0.5 counted in each (bend_6c_<case>.ppm: grey Bend, red the shadow, blue the boxes,
//    yellow shadowed lit ground). Cases: the ground alone; the boxes in the depth Bend marches, with ShadeGround's window
//    (the game's at 3840 wide; at 256 x 144 a ray climbing a wall passed the default 0.5 % between two pixels, so the case
//    also ran it x 15 there); the boxes in the main depth alone (O1's start depth, as 6b: the units, trees and buildings
//    in the game).
// 6d. The game's sun shadow map at 1024 (Rays Replace Shadow Maps' smaller map): the pre-pass mask's pixel shader
//    (census 0x8588D239: its light-space UV `clip x (0.5, -0.5) + (0.5, 0.5029297)`, one bilinear tap, an exponential
//    shadow test; every one of the 644 readers maps the same way, none has a texel-size constant for the map) over a
//    full-screen light-space ramp, on a G16R16 map holding a caster disc (depth 0.3, receivers at 0.5) drawn at 2048 and
//    at 1024: the same shadow but for edge pixels. Control: the 1024 map read as if it were 2048 texels wide (its UVs
//    doubled: what a texel-size constant baked for 2048 would do), the shadow elsewhere.
// 9. Guides (ray_tracing.hpp BindGuides: the rays' bounce and reflections): the three guide targets made by D3D9Ex and
//    opened by D3D11 (B8G8R8A8, RGBA16F x 2) as render targets 1-3 beside a 10-bit scene target: ColorFill clears them
//    (RGBA16F too), each target's write mask holds, a blended draw (SRCALPHA / INVSRCALPHA: D3D9's one blend state)
//    lerps the normal by the alpha (its w oC0's) and keeps the water's position whole (rgb / w, oC3.w 1), D3D11 reads
//    what D3D9 wrote; unbound again after.
// 10. The trace point (ray_tracing.hpp ShadeBeforeMainPass, GT-VBAO as its row): with the game's AA off the pre-pass and
//    the main pass bind one depth and the main pass clears it after the mask's copy (run_rn2_rt_084045's frame trace,
//    0x0C1E65C0): a main-pass draw (OnSceneDraw) never shades, the clear (OnClearDepthStencilView, outside a scene) does
//    once over the ground's depth (test 6's occlusion exactly), nothing after D3D9's clear does again; with a main depth of
//    its own (the B0 trace's layout) its clear doesn't, its first draw does.
// 11. The rays' gate (ray_tracing.hpp rays_frame / SceneWanted, the replay's recording) with no helper (rt_core never
//    traces): 125 frames try at 0, 60, 120 and record 0, 59, 60, 119, 120 (a try's frame and the one before), GT-VBAO in
//    every frame; GT-VBAO off: the ground's depth copied in the try's frame alone; a due frame without a trace point
//    tries nothing and moves the try 60 frames on; one "not tracing" log line in all of it.
//    Rays Off Above at 600 m, the eye at 672 m: no try and nothing recorded in 70 frames, no "not tracing" line; at 0 m
//    the next frame tries; a line with the eye's height at each change.
//    Rays Replace Shadow Maps' skip (SkipsShadowMapDraw), its target set as learned (the mock list has no shader hash):
//    a draw into it skipped, kept under each of its 7 conditions.
// H2 (renodx-tw-dlaa64.exe beside this exe; argv[2] dlss / fsr / xess):
// 7. Evaluate on a synthetic aliased frame (the ground quad's hard edges drawn with each frame's jitter) for 24 frames:
//    a result each frame after the first, written back into the scene; flat pixels within 3 codes of the aliased
//    reference (99%), at least half of the edge pixels between the two colours.
// 8. Frame generation (argv[2] dlss: the helper's Auto backend, DLSS-G here) over this window (its client area the
//    frame, over the screen), 300 frames at about 60 a second (the D3D9Ex device presenting under it as the game's
//    does, its back buffer frame-sized): the final post's FP16 target into the shared HUD-less texture at the next draw
//    (KeepHudless), the frame ready at the present, KeepFrame's HUD-less pass through the proxy's swap chain shader
//    (HDR10: its PQ code of the post's grey within 2), the inputs Evaluate kept (near 50 m and far 5e5 m from the trace
//    camera, its forward axis), and the requests the proxy's present makes (frame_generation's OnReshadePresent,
//    without ReShade's runtime) all answered once the first is, frame generation not failed. DLSS-G generates only while the
//    foreground window belongs to its process or that process's parent [NV: Streamline 2.14.16 source/core/sl.extra/extra.cpp
//    :93-122 hasFocus], and Windows may refuse a test started in the background the front: 2 a rendered frame is checked
//    where this window was in front for the last 60 presents, else printed as not judged.
// 12. The rays end to end (ray_tracing.hpp ShadeGround with Ray-Traced Ground Shadows and the helper's ray tracing): the
//    ground and a plateau floating 1,000 units over its middle (test 6's) drawn by the census ground VS at the trace
//    camera's world (coordinates near 2e6 world units) and recorded as the replay records scene draws, the next frame's
//    trace point captures them (CaptureScene), the helper traces toward a low sun over +x, the visibility goes into the
//    mask (the game's term 0.5 there before): where the CPU finds the plateau in a ground pixel's way to the sun the mask
//    is shadowed (90% of those pixels), elsewhere lit (99%), in each of 24 traced frames (their first 16 captured as
//    drawn, then kept as still meshes); lit keeps the game's 0.5 (the darker of the two) in the first 16, the rays' 1
//    with Rays Replace Shadow Maps in the last 8. The objects' s15 (rt_object_visibility): alpha 1 (the rays taken) in
//    the plateau's shadow and 0 where the rays found the sun (the game's factor kept; the R32F visibility bound before
//    read alpha 1 everywhere), 1 everywhere with Rays Replace Shadow Maps. In world units the helper's scene data left
//    every triangle out (past 2e5 m): 0 shadowed. The pre-pass drawn with the bridge's jitter (OnDraw's), the helper's
//    start positions within 5 cm of the CPU's ground points at D3D9's pixel centres in the first traced frame (with the
//    game's unjittered camera at D3D11's texel centres: up to 0.69 m under the ground, every pixel shadowed). Each traced
//    frame's request as NRD's Run reads it (nrd_d3d12.hpp): clip w the view depth in metres (its row's length 1 within 0.5%), the
//    jitter the pre-pass was drawn with within 0.001 pixels (off by D3D9's half pixel without the request's own words); a point
//    50 m before the camera at view depth 50 (Units Ray Tracing Range compares it: rt_sway.hlsli InViewRange); NRD SIGMA in the
//    helper's status (12b's: the row's default).
// 12b. The CPU's steps a frame at the game's scene draw count (run_rn3_rt_093315's capture line: 1,806 scene draws,
//    1,654 kept, 152 captured): 1,654 still tiles and 152 moving 40 units a frame (512 triangles each) over the ground,
//    recorded as the replay records them and traced each frame with object shadows, rt_core's profile on (ray_tracing.hpp's
//    steps time with it); 60 frames after 40 to settle (the still ones kept after 16). Printed, every frame traced checked.
//    No game GPU work here: the D3D9 wait is the harness's own pre-pass, the rest the add-on's and the helper's.
// 12d. The ground's traced bounce into s14 (ShadeGround with Ground Light Bounce at Ray-Traced, then Path-Traced; bounce_sum.cpp
//    runs the texel pass alone), on 99% of the open ground, in the first frame with a bounce and at the end: Ray-Traced (the
//    control, 200 frames) x 1 and the bounce's own light; Path-Traced x 0 and the bounce's light with the game's ambient as light
//    beside it until rt_core takes that out (its PATH_AMBIENT_FRAMES of paths), the bounce's alone from then on. Then the light
//    itself, against the ambient x the sky seen (light_holds): on the open ground, before a wall the last picture holds no light of (the
//    paths light it themselves), and before it while the last picture is nearly black.
//    Faults (run.ps1 -Fault): replaced (the add-on never tells its pass so; the last light alone fails), sky (no ambient cube: no sky),
//    twice (the helper not told that the picture holds the sky: the wall's foot alone fails), basic (rt_core's own Balanced ReSTIR
//    Light in place of Ray Traced: the asked flags and the helper's own line fail).
// 12e. A sprite under the paths with the real helper: the atlas's second layer and one card of it before the ground. Once the
//    paths have the ambient's place, on 99% of the card's pixels: its s14 texel x 0, the helper's albedo and normal guides its own.
//    Fault (run.ps1 -Fault bare): the atlas without its second layer; the guides alone fail.
// 12f. Cut-outs in the rays (argv[3] cut: with tests 1 to 5 and 7 alone; bridge_replay.hpp FindCutOut): cards 2 m over the ground, not on
//    the screen, recorded with the game's own render states, shaders' hashes and vertex formats; their masks 2048 x 2048 D3D9 textures
//    filled by UpdateTexture. Each card's shadow on the ground against the CPU's own mask along the way to the sun (95% of its lit and
//    of its dark pixels; the edge of an alpha ramp within 2 of 512 texels), in the first traced frame, kept still after 17, after a
//    mask is filled again or a cut-off changes (within PLACE_STILL_FRAMES + 2 frames), after ReleaseMasks, bridge::Release and the
//    proxy's OnDestroyDevice, and after a long still time. The rows: see Card's list there.
//    Faults (run.ps1 -Cut -Fault): each names the row it must break in run.ps1.
// 13. Time Each Pass (bridge.hpp, no helper): a requested frame stamped at its start, the camera pass, the bloom, the
//    final post and its present, the bounds it didn't reach (the trace point, the anti-aliasing) -1, in order, answered
//    a few presents on, nothing stamped after.
#include "test/tw_ruse_bridge/scene.hpp"
#include "test/tw_ruse_bridge/vbao_reference.hpp"

#include <numbers>
#include <optional>

int main(int argc, char** argv) {
  // Unbuffered: a crash keeps every line printed before it (run.ps1 pipes the output: fully buffered otherwise).
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string census = (argc > 1) ? argv[1] : R"(C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\nontw\ruse\census\cso)";
  const std::string upscaler = (argc > 2) ? argv[2] : "dlss";
  // Tests 1 to 5 (the set-up H2 needs), 7 and 12 alone: nothing paced, a short run on a shared GPU ticket (run.ps1 -AntiAliasing).
  const bool anti_aliasing_alone = argc > 3 && (std::string(argv[3]) == "aa" || std::string(argv[3]) == "cut");
  // Tests 1 to 5, 7 and 12f alone (run.ps1 -Cut); argv[4] short: without 12f's long still time; bench: 12f's CPU steps alone (-Bench).
  const bool cut_outs_alone = argc > 3 && std::string(argv[3]) == "cut";
  const bool cut_outs_short = argc > 4 && std::string(argv[4]) == "short";
  const bool cut_outs_bench = argc > 4 && std::string(argv[4]) == "bench";
  // The DLSS Preset of 7: K, M or N (NVIDIA's); else the row's default, L.
  const char preset = (argc > 4 && !cut_outs_alone) ? argv[4][0] : 'L';
  Devices devices = MakeDevices();
  auto* host = devices.host.Get();

  mock::Device proxy_device;
  proxy_device.native = devices.proxy;
  renodx::utils::device_proxy::proxy_device_reshade = &proxy_device;
  struct HostDevice : mock::Device {
    IDirect3DDevice9Ex* host = nullptr;
    uint64_t get_native() const override { return reinterpret_cast<uint64_t>(host); }
    reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d9; }
  } host_device;
  host_device.host = host;
  mock::CommandList command_list;
  command_list.owner = &host_device;

  auto& state = bridge::state;
  state.width = WIDTH;
  state.height = HEIGHT;
  state.display_width = DISPLAY_WIDTH;
  state.display_height = DISPLAY_HEIGHT;
  REQUIRE(SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(__bridge_quad.data()), state.quad.GetAddressOf())));
  REQUIRE(SUCCEEDED(host->CreatePixelShader(reinterpret_cast<const DWORD*>(__bridge_prepare.data()), state.prepare.GetAddressOf())));
  REQUIRE(SUCCEEDED(host->CreatePixelShader(reinterpret_cast<const DWORD*>(__bridge_writeback.data()), state.writeback.GetAddressOf())));
  constexpr std::array<D3DVERTEXELEMENT9, 2> QUAD_LAYOUT = {{{0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(QUAD_LAYOUT.data(), state.quad_layout.GetAddressOf())));

  GroundDraw ground_draw;
  const std::vector<uint8_t> ground_vs = ReadFile(census + R"(\0xF01502EA.vs_3_0.cso)");
  REQUIRE(!ground_vs.empty());
  REQUIRE(SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(ground_vs.data()), ground_draw.shader.GetAddressOf())));
  constexpr std::array<D3DVERTEXELEMENT9, 2> GROUND_LAYOUT = {{{0, 0, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
  REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(GROUND_LAYOUT.data(), ground_draw.layout.GetAddressOf())));
  ComPtr<IDirect3DPixelShader9> jitter_ps;
  ComPtr<IDirect3DPixelShader9> flat_ps;
  const ComPtr<ID3DBlob> jitter_code = Compile(JITTER_PS, "ps_3_0");
  const ComPtr<ID3DBlob> flat_code = Compile(FLAT_PS, "ps_3_0");
  REQUIRE(SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(jitter_code->GetBufferPointer()), jitter_ps.GetAddressOf())));
  REQUIRE(SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(flat_code->GetBufferPointer()), flat_ps.GetAddressOf())));

  const Matrix view_projection = ToDouble(VIEW_PROJECTION);
  const std::array<float, 16> inverse_float = ToFloat(Inverse(view_projection));
  const Matrix inverse = ToDouble(inverse_float);
  const Ground ground = MakeGround(inverse);

  // 1. Shared pairs.
  REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_A16B16G16R16F, &state.color));
  REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_R32F, &state.depth));
  REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_G16R16F, &state.motion));
  REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_A16B16G16R16F, &state.output));

  // 2. INTZ: the ground into the game's (readable) depth, read through prepare.
  const ComPtr<IDirect3DTexture9> depth_texture = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL);
  REQUIRE(depth_texture != nullptr);
  const ComPtr<IDirect3DSurface9> depth_surface = Level(depth_texture.Get());
  // Made readable as ReShade reports it: init_resource_view with the texture as the resource and its level-0 surface as
  // the view, the handle the binds give.
  const auto register_depth = [&] {
    bridge::OnInitDepthView(&host_device, {reinterpret_cast<uint64_t>(depth_texture.Get())}, reshade::api::resource_usage::depth_stencil,
                            reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                            {reinterpret_cast<uint64_t>(depth_surface.Get())});
  };
  const ComPtr<IDirect3DTexture9> scratch = MakeTarget(host, D3DFMT_A8R8G8B8);
  const ComPtr<IDirect3DSurface9> scratch_surface = Level(scratch.Get());
  host->SetRenderTarget(0, scratch_surface.Get());
  host->SetDepthStencilSurface(depth_surface.Get());
  REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0)));
  host->SetRenderState(D3DRS_ZENABLE, TRUE);
  host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
  host->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
  const std::array<float, 4> white = {1, 1, 1, 1};
  host->SetPixelShaderConstantF(0, white.data(), 1);
  DrawGround(host, ground_draw, flat_ps.Get(), ground, &VIEW_PROJECTION, VIEW_PROJECTION);
  host->SetDepthStencilSurface(nullptr);

  const ComPtr<IDirect3DTexture9> velocity = MakeTarget(host, D3DFMT_A8R8G8B8);
  {
    // The far plane's value everywhere (still: 128 = 0.502), an object's own velocity (+40, -24 codes) in a patch.
    std::vector<uint32_t> pixels(static_cast<size_t>(WIDTH) * HEIGHT, 0xFF808080u);
    for (UINT y = 40 * SCENE_SCALE; y < 60 * SCENE_SCALE; ++y) {
      for (UINT x = 100 * SCENE_SCALE; x < 140 * SCENE_SCALE; ++x) pixels[(y * WIDTH) + x] = 0xFF00A868u;  // G 168, B 104
    }
    Fill(host, velocity.Get(), D3DFMT_A8R8G8B8, pixels);
  }

  // The camera moved 60 units along x and 20 along y since the last frame: the previous view-projection of a translated world.
  const Matrix moved = Multiply(view_projection, {1, 0, 0, 60, 0, 1, 0, 20, 0, 0, 1, 0, 0, 0, 0, 1});
  const std::array<float, 16> previous_float = ToFloat(moved);
  const Matrix previous = ToDouble(previous_float);
  // The camera pass's c0-c8 (`previous`, `inverse`, RenderDt) as the add-on keeps them: Evaluate's prepare constants.
  std::array<float, 36> camera_registers = {};
  std::ranges::copy(previous_float, camera_registers.begin());
  std::ranges::copy(inverse_float, camera_registers.begin() + 16);
  camera_registers[32] = RENDER_DT;

  for (const D3DFORMAT format : {D3DFMT_A2R10G10B10, D3DFMT_A2B10G10R10}) {
    const ComPtr<IDirect3DTexture9> scene = MakeTarget(host, format);
    if (scene == nullptr) {
      std::printf("scene format %d: not a render-target texture here, skipped\n", static_cast<int>(format));
      continue;
    }
    std::vector<uint32_t> pattern(static_cast<size_t>(WIDTH) * HEIGHT);
    for (size_t index = 0; index < pattern.size(); ++index) {
      pattern[index] = Pack({static_cast<uint32_t>(index % 1024), static_cast<uint32_t>((index * 7) % 1024),
                             static_cast<uint32_t>((index * 13) % 1024)},
                            format);
    }
    for (const float hdr_param : {1.f, 2.f, 4.f}) {
      Fill(host, scene.Get(), format, pattern);
      const bool game_velocity = (hdr_param == 2.f);
      const std::array<float, 44> constants =
          bridge::PrepareConstants(camera_registers, WIDTH, HEIGHT, hdr_param, game_velocity, {.Width = WIDTH, .Height = HEIGHT});
      const std::array<IDirect3DSurface9*, 3> inputs = {state.color.host_surface.Get(), state.depth.host_surface.Get(), state.motion.host_surface.Get()};
      const std::array<IDirect3DBaseTexture9*, 3> sources = {scene.Get(), depth_texture.Get(), velocity.Get()};
      host->BeginScene();
      bridge::DrawQuad(host, inputs, state.prepare.Get(), sources, constants);
      host->EndScene();
      bridge::WaitHost(host);

      // 3. The colour as light (D3D11 reads what D3D9 wrote).
      const std::vector<uint8_t> color = ReadProxy(devices, state.color.proxy.Get(), 8);
      double worst_color = 0;
      for (size_t index = 0; index < pattern.size(); ++index) {
        const std::array<uint32_t, 3> codes = Codes(pattern[index], format);
        for (int channel = 0; channel < 3; ++channel) {
          const double expected = std::pow(codes[channel] / 1023.0 * hdr_param, 2.2);
          const double got = Half(color, (index * 4) + channel);
          worst_color = std::max(worst_color, std::abs(got - expected) / std::max(expected, 1e-3));
        }
      }
      std::printf("format %d HDRParam %.0f: colour worst relative %.2e\n", static_cast<int>(format), hdr_param, worst_color);
      CHECK(worst_color < 2e-3);

      if (format == D3DFMT_A2R10G10B10 && hdr_param == 1.f) {
        // 2. The depth.
        const std::vector<uint8_t> depth = ReadProxy(devices, state.depth.proxy.Get(), 4);
        double worst_depth = 0;
        size_t on_ground = 0;
        size_t off_wrong = 0;
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            const GroundHit hit = HitGround(inverse, ground, x, y);
            const float got = Float(depth, (y * WIDTH) + x);
            if (hit.inside > 0.01) {
              ++on_ground;
              const Vector clip = Transform(view_projection, hit.point);
              worst_depth = std::max(worst_depth, std::abs(got - (clip[2] / clip[3])));
            } else if (hit.inside < -0.01 && got != 1.f) {
              ++off_wrong;
            }
          }
        }
        std::printf("INTZ: %zu ground pixels, worst %.2e; off the quad not 1: %zu\n", on_ground, worst_depth, off_wrong);
        CHECK(on_ground > 1000 * SCENE_AREA);
        CHECK(worst_depth < 1e-4);
        CHECK(off_wrong == 0);
      }

      if (format == D3DFMT_A2R10G10B10 && hdr_param <= 2.f) {
        // 4. The motion against the CPU's reprojection of the same depth (pixel centres as the shader's uv).
        const std::vector<uint8_t> depth = ReadProxy(devices, state.depth.proxy.Get(), 4);
        const std::vector<uint8_t> motion = ReadProxy(devices, state.motion.proxy.Get(), 4);
        double worst_camera = 0;
        double worst_object = 0;
        double worst_camera_pixels = 0;
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            const size_t index = (y * WIDTH) + x;
            const double ndc_x = (2.0 * (x + 0.5) / WIDTH) - 1.0;
            const double ndc_y = 1.0 - (2.0 * (y + 0.5) / HEIGHT);
            const Vector world = Unproject(inverse, ndc_x, ndc_y, Float(depth, index));
            const Vector last = Transform(previous, world);
            std::array<double, 2> expected = {-(ndc_x - (last[0] / last[3])) * 0.5 * WIDTH, (ndc_y - (last[1] / last[3])) * 0.5 * HEIGHT};
            const bool object = game_velocity && x >= 100 * SCENE_SCALE && x < 140 * SCENE_SCALE && y >= 40 * SCENE_SCALE
                                && y < 60 * SCENE_SCALE;
            if (object) {
              const double to_velocity = 0.05 / RENDER_DT;
              expected = {-((168 / 255.0) - 0.5019608) / to_velocity * 0.5 * WIDTH, ((104 / 255.0) - 0.5019608) / to_velocity * 0.5 * HEIGHT};
            }
            for (int axis = 0; axis < 2; ++axis) {
              const double error = std::abs(Half(motion, (index * 2) + axis) - expected[axis]);
              // 0.05 px: the add-on composes clip to last frame's clip in doubles (ClipToPreviousClip), so the shader's
              // float math never holds a world position (2e6 units here: that round trip was ~0.16 px off at 3840).
              const double allowed = std::max(0.05, 1e-3 * std::abs(expected[axis]));
              double& worst = object ? worst_object : worst_camera;
              worst = std::max(worst, error / allowed);
              if (!object) {
                worst_camera_pixels = std::max(worst_camera_pixels, error);
              }
            }
          }
        }
        std::printf("motion (game velocity %d): camera worst %.2f of allowed (%.4f px), object %.2f\n",
                    game_velocity ? 1 : 0, worst_camera, worst_camera_pixels, worst_object);
        CHECK(worst_camera <= 1.0);
        CHECK(worst_object <= 1.0);
      }

      // 1 + 3. Output = colour on D3D11, written back into the scene by D3D9: every code as it was.
      devices.context->CopyResource(state.output.proxy.Get(), state.color.proxy.Get());
      bridge::WaitProxy(devices.proxy.Get(), devices.context.Get());
      const ComPtr<IDirect3DSurface9> scene_surface = Level(scene.Get());
      const std::array<IDirect3DSurface9*, 1> target = {scene_surface.Get()};
      const std::array<IDirect3DBaseTexture9*, 1> result = {state.output.host.Get()};
      host->BeginScene();
      bridge::DrawQuad(host, target, state.writeback.Get(), result, constants);
      host->EndScene();
      const std::vector<uint8_t> back = ReadHost(host, scene_surface.Get(), 4);
      size_t differing = 0;
      for (size_t index = 0; index < pattern.size(); ++index) {
        uint32_t pixel = 0;
        std::memcpy(&pixel, back.data() + (index * 4), 4);
        if (Codes(pixel, format) != Codes(pattern[index], format)) ++differing;
      }
      std::printf("format %d HDRParam %.0f: round trip, %zu of %zu pixels differ\n", static_cast<int>(format), hdr_param, differing, pattern.size());
      CHECK(differing == 0);
    }
  }

  // 5. Jitter: a scene draw (a viewport of the render size, an INTZ depth) after the game set its c0-c3.
  state.enabled = true;
  state.failed = false;
  state.ready = true;
  state.reset = false;  // a frame after a result
  state.depth_stencil = reinterpret_cast<uint64_t>(depth_surface.Get());
  register_depth();
  std::ranges::copy(VIEW_PROJECTION, state.vertex_constants.begin());
  // The offset 256 x 144's (5 / 16 and -1 / 5 of a pixel there) in parts of the frame: the census VS's float clip math at
  // the trace camera's 2e6 world units moves clip.xy by a share of the frame (~0.05 px at 3840: 14% of a 0.3125 px offset).
  state.jitter = {0.3125f * SCENE_SCALE, -0.2f * SCENE_SCALE};
  host->SetVertexShaderConstantF(0, VIEW_PROJECTION.data(), 4);
  // The sprite atlas's draws (and the bloom's first pass) with the game's AA off: the pre-pass's target and the
  // scene's depth, a smaller viewport (run_rn2_rt_084045's frame trace: 2048 x 2048, 1920 x 1080): no scene draws, the
  // game's c0-c3.
  state.viewport_is_frame_sized = false;
  CHECK(!bridge::IsSceneDraw());
  bridge::OnDraw(&command_list, 0);
  std::array<float, 16> atlas_rows = {};
  host->GetVertexShaderConstantF(0, atlas_rows.data(), 4);
  CHECK(atlas_rows == VIEW_PROJECTION && state.jittered_group < 0);
  // The jitter the frame's scene draws took (the rays' camera, O1's kept depth): none until a scene draw takes it.
  CHECK(bridge::DrawnJitter() == (std::array<float, 2>{}));
  state.viewport_is_frame_sized = true;
  CHECK(bridge::IsSceneDraw());
  bridge::OnDraw(&command_list, 0);
  CHECK(bridge::DrawnJitter() == state.jitter);
  std::array<float, 16> written = {};
  host->GetVertexShaderConstantF(0, written.data(), 4);
  const float offset_x = 2.f * state.jitter[0] / WIDTH;
  const float offset_y = -2.f * state.jitter[1] / HEIGHT;
  std::array<float, 16> expected_rows = VIEW_PROJECTION;
  for (int column = 0; column < 4; ++column) {
    expected_rows[column] += offset_x * VIEW_PROJECTION[12 + column];
    expected_rows[4 + column] += offset_y * VIEW_PROJECTION[12 + column];
  }
  CHECK(written == expected_rows);
  CHECK(state.jittered_group == 0);
  const ComPtr<IDirect3DTexture9> offsets = MakeTarget(host, D3DFMT_A32B32G32R32F);
  REQUIRE(offsets != nullptr);
  const ComPtr<IDirect3DSurface9> offsets_surface = Level(offsets.Get());
  host->SetRenderTarget(0, offsets_surface.Get());
  host->SetDepthStencilSurface(nullptr);
  host->SetRenderState(D3DRS_ZENABLE, FALSE);
  REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0)));
  DrawGround(host, ground_draw, jitter_ps.Get(), ground, nullptr, VIEW_PROJECTION);
  const std::vector<uint8_t> moved_pixels = ReadHost(host, offsets_surface.Get(), 16);
  double worst_jitter = 0;
  size_t covered = 0;
  for (size_t index = 0; index < static_cast<size_t>(WIDTH) * HEIGHT; ++index) {
    if (Float(moved_pixels, (index * 4) + 3) != 1.f) continue;
    ++covered;
    worst_jitter = std::max({worst_jitter, static_cast<double>(std::abs(Float(moved_pixels, index * 4) - offset_x) / std::abs(offset_x)),
                             static_cast<double>(std::abs(Float(moved_pixels, (index * 4) + 1) - offset_y) / std::abs(offset_y))});
  }
  std::printf("jitter: %zu pixels, worst %.2e of the offset\n", covered, worst_jitter);
  CHECK(covered > 1000 * SCENE_AREA);
  CHECK(worst_jitter < 0.01);
  state.viewport_is_frame_sized = false;
  bridge::OnDraw(&command_list, 0);
  host->GetVertexShaderConstantF(0, written.data(), 4);
  CHECK(std::memcmp(written.data(), VIEW_PROJECTION.data(), sizeof(written)) == 0);
  CHECK(state.jittered_group < 0);
  // The scene's depth goes at the present (none left for the next frame's Evaluate), an INTZ depth with its view.
  state.viewport_is_frame_sized = true;
  bridge::OnDraw(&command_list, 0);
  CHECK(state.scene_depth == state.depth_stencil);
  state.frames_without_bloom = 0;
  bridge::OnPresent(host);
  CHECK(state.scene_depth == 0);
  // A scene frame that never reached the bloom (the in-game HDR setting off); a frame without a scene (a menu) says nothing.
  CHECK(state.frames_without_bloom == 1);
  bridge::OnPresent(host);
  CHECK(state.frames_without_bloom == 1);
  bridge::OnDestroyDepthView(&host_device, {state.depth_stencil});
  CHECK(!bridge::IsSceneDraw());
  register_depth();
  // No scene draws from the bloom (Evaluate, here returning at once) to the present, none with the final post's depth
  // (another INTZ depth: the back buffer's), the scene's own depth never the post's.
  CHECK(bridge::IsSceneDraw());
  bridge::OnDraw(&command_list, 0);
  state.camera_valid = false;
  bridge::Evaluate(&command_list, __bridge_quad, __bridge_prepare, __bridge_writeback);
  CHECK(!bridge::IsSceneDraw());
  bridge::OnPresent(host);
  CHECK(bridge::IsSceneDraw() && state.frames_without_bloom == 0);
  const uint64_t scene_depth_handle = state.depth_stencil;
  constexpr uint64_t POST_DEPTH = 0x7E57D00Du;
  bridge::OnInitDepthView(&host_device, {}, reshade::api::resource_usage::depth_stencil,
                          reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                          {POST_DEPTH});
  bridge::OnDraw(&command_list, 0);
  state.depth_stencil = POST_DEPTH;
  bridge::OnFinalPost(&command_list, true, state.frame);
  CHECK(!bridge::IsSceneDraw());
  state.depth_stencil = scene_depth_handle;
  bridge::OnFinalPost(&command_list, true, state.frame);
  CHECK(state.post_depth == POST_DEPTH && bridge::IsSceneDraw());
  // Final posts without a camera pass (the game's lowest shader quality): the red line from the 60th on, gone with the next one.
  CHECK(state.frames_without_camera == 0);
  for (int post = 0; post < 60; ++post) bridge::OnFinalPost(&command_list, true, state.frame - 1);
  CHECK(state.frames_without_camera == 60);
  bridge::OnFinalPost(&command_list, true, state.frame);
  CHECK(state.frames_without_camera == 0);
  bridge::OnDestroyDepthView(&host_device, {POST_DEPTH});
  CHECK(state.post_depth == 0);
  state.viewport_is_frame_sized = false;
  bridge::OnDraw(&command_list, 0);
  // After a reset (no result yet, or the helper lost) the next frame's jitter is 0 and the scene draws keep the game's c0-c3.
  state.reset = true;
  bridge::OnPresent(host);
  CHECK(state.jitter[0] == 0.f && state.jitter[1] == 0.f);
  state.viewport_is_frame_sized = true;
  host->SetVertexShaderConstantF(0, VIEW_PROJECTION.data(), 4);
  bridge::OnDraw(&command_list, 0);
  host->GetVertexShaderConstantF(0, written.data(), 4);
  CHECK(std::memcmp(written.data(), VIEW_PROJECTION.data(), sizeof(written)) == 0 && state.jittered_group < 0);
  state.viewport_is_frame_sized = false;

  // 5c. A skinned draw (0x1992D6A0: its bones in c0-c191, the camera in c192-c195): each pixel of a plane in perspective,
  // through a bone that turns and moves it, is the plane's point the jitter moved there; the bones and every other
  // constant stay the game's during the draw, and all of them after it.
  {
    const std::vector<uint8_t> skinned_code = ReadFile(census + R"(\0x1992D6A0.vs_3_0.cso)");
    REQUIRE(!skinned_code.empty());
    ComPtr<IDirect3DVertexShader9> skinned_vs;
    REQUIRE(SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(skinned_code.data()), skinned_vs.GetAddressOf())));
    const ComPtr<ID3DBlob> surface_code = Compile("float4 main(float2 surface : TEXCOORD0) : COLOR0 { return float4(surface, 1, 1); }", "ps_3_0");
    ComPtr<IDirect3DPixelShader9> surface_ps;
    REQUIRE(SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(surface_code->GetBufferPointer()), surface_ps.GetAddressOf())));
    struct SkinnedVertex {
      std::array<float, 3> position;
      std::array<uint8_t, 4> bones;
      std::array<float, 2> surface;
    };
    constexpr std::array<D3DVERTEXELEMENT9, 4> SKINNED_LAYOUT = {
        {{0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
         {0, 12, D3DDECLTYPE_UBYTE4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDINDICES, 0},
         {0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
         D3DDECL_END()}};
    ComPtr<IDirect3DVertexDeclaration9> skinned_layout;
    REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(SKINNED_LAYOUT.data(), skinned_layout.GetAddressOf())));
    constexpr uint8_t BONE = 5;
    const auto plane = [](double u, double v) { return std::array<double, 3>{(u * 20) - 10, (v * 12) - 6, 8 + (12 * v)}; };
    std::array<SkinnedVertex, 4> vertices = {};
    for (int corner = 0; corner < 4; ++corner) {
      const float u = static_cast<float>(corner & 1);
      const float v = static_cast<float>(corner >> 1);
      const auto point = plane(u, v);
      vertices[corner] = {.position = {static_cast<float>(point[0]), static_cast<float>(point[1]), static_cast<float>(point[2])},
                          .bones = {BONE, BONE, BONE, BONE}, .surface = {u, v}};
    }
    std::array<float, 1024> constants = {};
    for (size_t index = 0; index < constants.size(); ++index) constants[index] = 0.25f + (0.001f * static_cast<float>(index));
    const std::array<float, 12> bone = {0.8f, -0.6f, 0.f, 1.5f, 0.6f, 0.8f, 0.f, -0.5f, 0.f, 0.f, 1.f, 2.f};  // a turn about z, a move
    const std::array<float, 16> camera_rows = {1.2f, 0.f, 0.f, 0.f, 0.f, 1.9f, 0.f, 0.f, 0.f, 0.f, 1.f, -1.f, 0.f, 0.f, 1.f, 0.f};
    std::ranges::copy(bone, constants.begin() + (BONE * 12));
    std::ranges::copy(camera_rows, constants.begin() + (192 * 4));
    const auto skinned = std::ranges::lower_bound(ruse::replay::SHADERS, 0x1992D6A0u, {}, &ruse::replay::ReplayShader::hash);
    REQUIRE(skinned != ruse::replay::SHADERS.end() && skinned->hash == 0x1992D6A0u);
    CHECK(skinned->clip == 192);
    const auto device_constants = [&] {
      std::array<float, 1024> held = {};
      host->GetVertexShaderConstantF(0, held.data(), 256);
      return held;
    };
    host->SetVertexShaderConstantF(0, constants.data(), 256);
    bridge::OnPushConstants(2, 0, static_cast<uint32_t>(constants.size()), constants.data());
    state.reset = false;
    state.jitter = {0.3125f * SCENE_SCALE, -0.2f * SCENE_SCALE};
    host->SetRenderTarget(0, offsets_surface.Get());
    host->SetDepthStencilSurface(nullptr);
    host->SetRenderState(D3DRS_ZENABLE, FALSE);
    host->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    host->SetVertexShader(skinned_vs.Get());
    host->SetPixelShader(surface_ps.Get());
    host->SetVertexDeclaration(skinned_layout.Get());
    std::array<double, 2> worst = {};
    for (const bool jittered : {false, true}) {
      state.viewport_is_frame_sized = jittered;
      bridge::OnDraw(&command_list, skinned->clip);
      std::array<float, 1024> held = device_constants();
      CHECK(state.jittered_group == (jittered ? 192 : -1));
      CHECK(!jittered || held != constants);
      std::ranges::copy(camera_rows, held.begin() + (192 * 4));
      CHECK(held == constants);
      host->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
      host->BeginScene();
      host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices.data(), sizeof(SkinnedVertex));
      host->EndScene();
      const std::vector<uint8_t> pixels = ReadHost(host, offsets_surface.Get(), 16);
      size_t drawn_pixels = 0;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const size_t index = ((static_cast<size_t>(y) * WIDTH) + x) * 4;
          if (Float(pixels, index + 3) != 1.f) continue;
          ++drawn_pixels;
          const auto point = plane(Float(pixels, index), Float(pixels, index + 1));
          std::array<double, 3> world = {};
          for (int row = 0; row < 3; ++row) {
            world[row] = (bone[row * 4] * point[0]) + (bone[(row * 4) + 1] * point[1]) + (bone[(row * 4) + 2] * point[2]) + bone[(row * 4) + 3];
          }
          // D3D9's pixel centres are at whole pixels.
          const double off_x = ((2.0 * x / WIDTH) - 1) - (camera_rows[0] * world[0] / world[2]) - (jittered ? offset_x : 0.f);
          const double off_y = (1 - (2.0 * y / HEIGHT)) - (camera_rows[5] * world[1] / world[2]) - (jittered ? offset_y : 0.f);
          worst[jittered ? 1 : 0] = std::max({worst[jittered ? 1 : 0], std::abs(off_x / offset_x), std::abs(off_y / offset_y)});
        }
      }
      CHECK(drawn_pixels > 1000 * SCENE_AREA);
    }
    std::printf("skinned jitter: off by %.2e of the offset (without the jitter %.2e)\n", worst[1], worst[0]);
    CHECK(worst[1] < 0.01 && worst[0] < 0.01);
    // A rigid draw after it: the units' camera the game's again, its own jittered; then all the game's.
    bridge::OnDraw(&command_list, 0);
    std::array<float, 1024> held = device_constants();
    CHECK(state.jittered_group == 0 && std::equal(held.begin() + 16, held.end(), constants.begin() + 16) && held != constants);
    // No camera to move (-1): nothing jittered, the frame's other draws keep theirs.
    bridge::OnDraw(&command_list, -1);
    CHECK(device_constants() == constants && state.jittered_group < 0);
    state.viewport_is_frame_sized = false;
    bridge::OnDraw(&command_list, 0);
    CHECK(device_constants() == constants);
    state.reset = true;
    state.jitter = {};
  }

  // 5b. The textures' bias with the jitter: the game's own (0, or -0.5 by material, set between the draws too) - 1 on s0 to
  // s12 with DLSS and FSR (a scene below the screen's size: more), the game's again after the scene's draws; none with XeSS, on s13 to s15 or without the hook.
  {
    const auto bias_of = [&](DWORD sampler) {
      DWORD value = 0;
      host->GetSamplerState(sampler, D3DSAMP_MIPMAPLODBIAS, &value);
      return std::bit_cast<float>(value);
    };
    const auto game_sets = [&](DWORD sampler, float bias) {
      host->SetSamplerState(sampler, D3DSAMP_MIPMAPLODBIAS, std::bit_cast<DWORD>(bias));
    };
    const auto draw = [&](bool jittered) {
      state.reset = false;
      state.viewport_is_frame_sized = jittered;
      bridge::OnDraw(&command_list, 0);
    };
    const uint32_t row_upscaler = state.upscaler;
    game_sets(3, -0.5f);
    draw(true);
    CHECK(bias_of(0) == 0.f && bias_of(3) == -0.5f && !state.samplers_biased);  // no hook
    draw(false);
    renodx::utils::vtable::Slot<SetSamplerStateFn> slot = {
        .object = host, .index = 69u, .original = &original_set_sampler_state, .replacement = &SetNativeSamplerState};
    renodx::utils::vtable::Install(&slot);
    state.sampler_hook = true;
    state.upscaler = twattila::dlaa_bridge::UPSCALER_XESS;
    // log2(render / display) for the scene's size (scene.hpp WIDTH), XeSS's whole bias.
    const float wanted = std::log2(static_cast<float>(WIDTH) / static_cast<float>(DISPLAY_WIDTH));
    draw(true);
    CHECK(bias_of(0) == wanted && bias_of(3) == wanted - 0.5f);
    draw(false);
    for (const uint32_t biased : {twattila::dlaa_bridge::UPSCALER_DLSS, twattila::dlaa_bridge::UPSCALER_FSR}) {
      state.upscaler = biased;
      draw(true);
      CHECK(bias_of(0) == wanted - 1.f && bias_of(3) == -0.5f + (wanted - 1.f) && bias_of(12) == wanted - 1.f && bias_of(13) == 0.f && bias_of(15) == 0.f);
      game_sets(3, 0.f);
      game_sets(4, -0.5f);
      game_sets(13, -0.5f);
      CHECK(bias_of(3) == wanted - 1.f && bias_of(4) == -0.5f + (wanted - 1.f) && bias_of(13) == -0.5f);
      draw(true);
      CHECK(bias_of(0) == wanted - 1.f && bias_of(3) == wanted - 1.f && bias_of(4) == -0.5f + (wanted - 1.f));
      draw(false);
      CHECK(bias_of(0) == 0.f && bias_of(3) == 0.f && bias_of(4) == -0.5f && bias_of(12) == 0.f && bias_of(13) == -0.5f);
      game_sets(4, 0.f);
      CHECK(bias_of(4) == 0.f);
      game_sets(3, -0.5f);
      game_sets(13, 0.f);
    }
    std::printf("texture bias: s0 %.1f, s3 %.1f after the scene's draws\n", bias_of(0), bias_of(3));
    game_sets(3, 0.f);
    renodx::utils::vtable::Uninstall(&slot);
    state.sampler_hook = false;
    state.upscaler = row_upscaler;
    state.reset = true;
  }

  // 5c. With the game's own anti-aliasing on (no scene draw), the patched shaders' textures hold the game's shading from the
  // first draw: s14 white (the occlusion; (1, 0, 0, 0) with the bounce), s13 and s15 red 1 and alpha 0; again after a Reset.
  {
    namespace rays = ruse::ray_tracing;
    const uint32_t samples_before = state.game_samples;
    state.game_samples = 4;
    state.viewport_is_frame_sized = true;
    CHECK(!bridge::IsSceneDraw());
    rays::state.objects = true;
    rays::state.vbao = true;
    rays::state.reflections = true;
    const auto texel_of = [&](DWORD sampler) {
      ComPtr<IDirect3DBaseTexture9> bound;
      ComPtr<IDirect3DTexture9> texture;
      ComPtr<IDirect3DSurface9> copy;
      D3DLOCKED_RECT locked = {};
      if (FAILED(host->GetTexture(sampler, bound.GetAddressOf())) || bound == nullptr || FAILED(bound.As(&texture))
          || FAILED(host->CreateOffscreenPlainSurface(1, 1, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, copy.GetAddressOf(), nullptr))
          || FAILED(host->GetRenderTargetData(Level(texture.Get()).Get(), copy.Get())) || FAILED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
        return 0xDEADBEEFu;
      }
      const uint32_t texel = *static_cast<const uint32_t*>(locked.pBits);
      copy->UnlockRect();
      return texel;
    };
    for (const bool bounce : {false, true}) {
      rays::state.bounce = bounce;
      for (const DWORD sampler : {13u, 14u, 15u}) host->SetTexture(sampler, nullptr);
      rays::ReleaseHost();
      CHECK(rays::state.unlit == nullptr && rays::state.kept_depth == nullptr);
      rays::BindUntraced(host);
      std::printf("game's anti-aliasing on, bounce %d: s13 %08X s14 %08X s15 %08X\n", bounce ? 1 : 0, texel_of(13), texel_of(14), texel_of(15));
      CHECK(texel_of(13) == 0x00FF0000u && texel_of(14) == (bounce ? 0x00FF0000u : 0xFFFFFFFFu) && texel_of(15) == 0xFF000000u);
    }
    for (const DWORD sampler : {13u, 14u, 15u}) host->SetTexture(sampler, nullptr);
    rays::ReleaseHost();
    rays::state.objects = false;
    rays::state.vbao = false;
    rays::state.reflections = false;
    rays::state.bounce = false;
    state.game_samples = samples_before;
    state.viewport_is_frame_sized = false;
  }

  // 6. GT-VBAO without the helper.
  if (!anti_aliasing_alone) {
    state = bridge::State{};
    state.width = WIDTH;
    state.height = HEIGHT;
    state.display_width = DISPLAY_WIDTH;
    state.display_height = DISPLAY_HEIGHT;
    std::ranges::copy(VIEW_PROJECTION, state.camera.begin());
    std::ranges::copy(inverse_float, state.camera.begin() + 16);
    state.camera[32] = RENDER_DT;
    state.camera_valid = true;
    register_depth();
    auto& rays = ruse::ray_tracing::state;
    rays.vbao = true;
    rays.prepass_depth = reinterpret_cast<uint64_t>(depth_surface.Get());
    rays.ground_mask = reinterpret_cast<uint64_t>(scratch.Get());
    const float quarter_x = 0.25f * (ground.box_max[0] - ground.box_min[0]);
    const float quarter_y = 0.25f * (ground.box_max[1] - ground.box_min[1]);
    const Ground plateau = {
        .box_min = {ground.box_min[0] + quarter_x, ground.box_min[1] + quarter_y, ground.box_min[2] + 1000.f, 1.f},
        .box_max = {ground.box_max[0] - quarter_x, ground.box_max[1] - quarter_y, ground.box_max[2] + 1000.f, 1.f},
        .height = ground.height + 1000.0,
    };
    host->SetRenderTarget(0, scratch_surface.Get());
    host->SetDepthStencilSurface(depth_surface.Get());
    REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0)));
    host->SetRenderState(D3DRS_ZENABLE, TRUE);
    host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    DrawGround(host, ground_draw, flat_ps.Get(), ground, &VIEW_PROJECTION, VIEW_PROJECTION);
    DrawGround(host, ground_draw, flat_ps.Get(), plateau, &VIEW_PROJECTION, VIEW_PROJECTION);
    host->SetDepthStencilSurface(nullptr);
    host->BeginScene();
    const bool shaded = ruse::ray_tracing::ShadeGround(&command_list);
    host->EndScene();
    REQUIRE(shaded);
    const std::vector<uint8_t> occlusion = ReadHost(host, rays.occlusion.host_surface.Get(), 4);

    // Plateau pixels (its top seen first), then the ground pixels near them on screen: "open" past OPEN pixels of the
    // nearest, "beside" within BESIDE (24 and 3 at 256 wide: GT-VBAO's radius is world units, its reach on screen scales).
    std::vector<uint8_t> on_plateau(static_cast<size_t>(WIDTH) * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) on_plateau[(y * WIDTH) + x] = HitGround(inverse, plateau, x, y).inside > -0.01 ? 1 : 0;
    }
    constexpr int OPEN = 24 * SCENE_SCALE;
    constexpr int BESIDE = 3 * SCENE_SCALE;
    // Pixels whose Chebyshev distance to a marked one is at most `radius` (a marked one in the square of side 2 x radius +
    // 1 around them), exact: each row's distance to its nearest marked pixel, then down each column the nearest row
    // within `radius` of one (the old square search was 721 x 721 a pixel at 4K).
    const auto near_marked = [](const std::vector<uint8_t>& marked, int radius) {
      constexpr int FAR_AWAY = 1 << 20;
      std::vector<int> row_distance(marked.size(), FAR_AWAY);
      for (size_t y = 0; y < HEIGHT; ++y) {
        int* row = row_distance.data() + (y * WIDTH);
        const uint8_t* marks = marked.data() + (y * WIDTH);
        int last = -FAR_AWAY;
        for (int x = 0; x < static_cast<int>(WIDTH); ++x) {
          if (marks[x] != 0) last = x;
          row[x] = x - last;
        }
        int next = 2 * FAR_AWAY;
        for (int x = static_cast<int>(WIDTH) - 1; x >= 0; --x) {
          if (marks[x] != 0) next = x;
          row[x] = std::min(row[x], next - x);
        }
      }
      std::vector<uint8_t> in_reach(marked.size());
      std::vector<int> last_row(WIDTH, -FAR_AWAY);
      for (int y = 0; y < static_cast<int>(HEIGHT); ++y) {
        for (size_t x = 0; x < WIDTH; ++x) {
          const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
          if (row_distance[index] <= radius) last_row[x] = y;
          in_reach[index] = (y - last_row[x] <= radius) ? 1 : 0;
        }
      }
      std::vector<int> next_row(WIDTH, 2 * FAR_AWAY);
      for (int y = static_cast<int>(HEIGHT) - 1; y >= 0; --y) {
        for (size_t x = 0; x < WIDTH; ++x) {
          const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
          if (row_distance[index] <= radius) next_row[x] = y;
          if (next_row[x] - y <= radius) in_reach[index] = 1;
        }
      }
      return in_reach;
    };
    const std::vector<uint8_t> within_open = near_marked(on_plateau, OPEN);
    const std::vector<uint8_t> within_beside = near_marked(on_plateau, BESIDE);
    double open_sum = 0;
    double open_lowest = 1;
    size_t open = 0;
    double beside_sum = 0;
    size_t beside = 0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
        if (on_plateau[index] != 0 || HitGround(inverse, ground, x, y).inside < 0.01) continue;
        const double value = Float(occlusion, index);
        if (within_open[index] == 0) {
          ++open;
          open_sum += value;
          open_lowest = std::min(open_lowest, value);
        } else if (within_beside[index] != 0) {
          ++beside;
          beside_sum += value;
        }
      }
    }
    const double open_mean = open_sum / std::max<size_t>(open, 1);
    const double beside_mean = beside_sum / std::max<size_t>(beside, 1);
    std::printf("GT-VBAO: open ground %zu pixels, mean %.4f, lowest %.4f; beside the plateau %zu pixels, mean %.4f\n", open, open_mean, open_lowest,
                beside, beside_mean);
    CHECK(open > 1000 * SCENE_AREA && open_mean > 0.95);
    CHECK(beside > 100 * SCENE_AREA && beside_mean < open_mean - 0.03);

    // What that occlusion has to be, over the depth and constants the pass had: at single pixels the formula in double
    // precision (vbao_reference.hpp), over the whole frame a second build of the shader's source (no optimization, IEEE
    // strict: no operation joined, moved or left out). The planted faults in that source must miss the formula.
    const std::vector<uint8_t> start_depth = ReadProxy(devices, state.depth.proxy.Get(), 4);
    vbao_reference::Frame formula_input = {.depth = reinterpret_cast<const float*>(start_depth.data()), .width = WIDTH, .height = HEIGHT};
    // The constants the pass just run had, for the formula.
    const auto read_settings = [&] {
      D3D11_BUFFER_DESC settings_desc = {};
      rays.vbao_settings->GetDesc(&settings_desc);
      settings_desc.Usage = D3D11_USAGE_STAGING;
      settings_desc.BindFlags = 0;
      settings_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Buffer> settings_copy;
      REQUIRE(settings_desc.ByteWidth >= sizeof(formula_input.settings)
              && SUCCEEDED(devices.proxy->CreateBuffer(&settings_desc, nullptr, settings_copy.GetAddressOf())));
      devices.context->CopyResource(settings_copy.Get(), rays.vbao_settings.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      REQUIRE(SUCCEEDED(devices.context->Map(settings_copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
      std::memcpy(formula_input.settings.data(), mapped.pData, sizeof(formula_input.settings));
      devices.context->Unmap(settings_copy.Get(), 0);
    };
    read_settings();
    // A grid over the frame; as many pixels again spread over those beside the plateau (the darkest, at its edges); and
    // over those at an outline, where a pixel's two neighbours on an axis lie on two surfaces (the normal takes the
    // nearer's).
    struct SampleSet {
      const char* name;
      std::vector<size_t> pixels;
    };
    std::array<SampleSet, 3> sample_sets = {{{.name = "over the frame"}, {.name = "beside the plateau"}, {.name = "at an outline"}}};
    constexpr size_t GRID = 8 * SCENE_SCALE;
    for (size_t y = GRID / 2 + 1; y < HEIGHT; y += GRID) {
      for (size_t x = GRID / 2 + 7; x < WIDTH; x += GRID) sample_sets[0].pixels.push_back((y * WIDTH) + x);
    }
    size_t beside_seen = 0;
    std::vector<size_t> outline;
    for (size_t y = 1; y + 1 < HEIGHT; ++y) {
      for (size_t x = 1; x + 1 < WIDTH; ++x) {
        const size_t index = (y * WIDTH) + x;
        if (on_plateau[index] == 0 && within_beside[index] != 0 && beside_seen++ % std::max<size_t>(beside / sample_sets[0].pixels.size(), 1) == 0) {
          sample_sets[1].pixels.push_back(index);
        }
        const auto on_two_surfaces = [&](size_t step) {
          const auto [near_side, far_side] = std::minmax({std::abs(Float(start_depth, index + step) - Float(start_depth, index)),
                                                         std::abs(Float(start_depth, index) - Float(start_depth, index - step))});
          return far_side > (10.f * near_side) + 5e-7f;  // past the depth's own steps (2^-24)
        };
        if (Float(start_depth, index) < 1.f && (on_two_surfaces(1) || on_two_surfaces(WIDTH))) outline.push_back(index);
      }
    }
    for (size_t index = 0; index < outline.size(); index += std::max<size_t>(outline.size() / 1000, 1)) sample_sets[2].pixels.push_back(outline[index]);
    constexpr double SECTOR = (1.0 / 128) + 1e-4;
    // Whether a picture is within one sector's share of the formula at 99% of each set's pixels.
    const auto is_formula = [&](const std::vector<uint8_t>& picture, const char* label) {
      bool holds = true;
      for (const auto& [name, pixels] : sample_sets) {
        double largest = 0;
        size_t near_enough = 0;
        for (const size_t index : pixels) {
          const double difference =
              std::abs(Float(picture, index) - vbao_reference::Occlusion(formula_input, static_cast<int>(index % WIDTH), static_cast<int>(index / WIDTH)));
          largest = std::max(largest, difference);
          if (difference <= SECTOR) ++near_enough;
        }
        std::printf("GT-VBAO, %s, against the formula in doubles, %s: largest difference %.4f, %zu of %zu within 1 / 128\n", label, name, largest,
                    near_enough, pixels.size());
        holds = holds && pixels.size() > 500 && near_enough * 100 >= pixels.size() * 99;
      }
      return holds;
    };
    CHECK(is_formula(occlusion, "the add-on's pass"));

    const std::string shader_path = (std::filesystem::path(__FILE__).parent_path() / "../../src/games/ruse/ground_vbao.cs_5_0.hlsl").lexically_normal().string();
    const std::vector<uint8_t> shader_file = ReadFile(shader_path);
    REQUIRE(!shader_file.empty());
    const D3D11_TEXTURE2D_DESC output_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                              .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    ComPtr<ID3D11Texture2D> second_output;
    ComPtr<ID3D11UnorderedAccessView> second_output_view;
    ComPtr<ID3D11ShaderResourceView> start_depth_view;
    REQUIRE(SUCCEEDED(devices.proxy->CreateTexture2D(&output_desc, nullptr, second_output.GetAddressOf()))
            && SUCCEEDED(devices.proxy->CreateUnorderedAccessView(second_output.Get(), nullptr, second_output_view.GetAddressOf()))
            && SUCCEEDED(devices.proxy->CreateShaderResourceView(state.depth.proxy.Get(), nullptr, start_depth_view.GetAddressOf())));
    // The occlusion from the shader's source, with `from` in it replaced by `to`.
    const auto second_build = [&](std::string_view from, std::string_view to) {
      std::string source(shader_file.begin(), shader_file.end());
      if (!from.empty()) {
        const size_t at = source.find(from);
        REQUIRE(at != std::string::npos && source.find(from, at + 1) == std::string::npos);
        source.replace(at, from.size(), to);
      }
      ComPtr<ID3DBlob> code;
      ComPtr<ID3DBlob> errors;
      const HRESULT compiled = D3DCompile(source.data(), source.size(), shader_path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                                          D3DCOMPILE_SKIP_OPTIMIZATION | D3DCOMPILE_IEEE_STRICTNESS, 0, code.GetAddressOf(), errors.GetAddressOf());
      if (FAILED(compiled)) std::printf("%s\n", (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
      REQUIRE(SUCCEEDED(compiled));
      ComPtr<ID3D11ComputeShader> shader;
      REQUIRE(SUCCEEDED(devices.proxy->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf())));
      auto* context = devices.context.Get();
      const std::array<float, 4> unwritten = {-1.f, -1.f, -1.f, -1.f};
      context->ClearUnorderedAccessViewFloat(second_output_view.Get(), unwritten.data());
      context->CSSetShader(shader.Get(), nullptr, 0);
      context->CSSetShaderResources(0, 1, start_depth_view.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, second_output_view.GetAddressOf(), nullptr);
      context->CSSetConstantBuffers(0, 1, rays.vbao_settings.GetAddressOf());
      context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
      ID3D11ShaderResourceView* no_view = nullptr;
      ID3D11UnorderedAccessView* no_output = nullptr;
      ID3D11Buffer* no_constants = nullptr;
      context->CSSetShaderResources(0, 1, &no_view);
      context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
      context->CSSetConstantBuffers(0, 1, &no_constants);
      return ReadProxy(devices, second_output.Get(), 4);
    };
    const std::vector<uint8_t> reference = second_build({}, {});
    double difference_sum = 0;
    double difference_most = 0;
    size_t within = 0;
    for (size_t index = 0; index < static_cast<size_t>(WIDTH) * HEIGHT; ++index) {
      const double difference = std::abs(Float(occlusion, index) - Float(reference, index));
      difference_sum += difference;
      difference_most = std::max(difference_most, difference);
      if (difference <= SECTOR) ++within;
    }
    const size_t pixels = static_cast<size_t>(WIDTH) * HEIGHT;
    std::printf("GT-VBAO against its strict build: mean difference %.2e, largest %.4f, %zu of %zu within 1 / 128\n", difference_sum / pixels, difference_most,
                within, pixels);
    CHECK(within * 100 >= pixels * 99);
    CHECK(is_formula(reference, "the strict build"));
    CHECK(!is_formula(second_build("normalize(sample_position) * range.y", "normalize(sample_position) * 0.f"), "CONTROL no thickness"));
    CHECK(!is_formula(second_build("side <= 1; side += 2", "side <= 0; side += 2"), "CONTROL one side of each slice"));
    CHECK(!is_formula(second_build("SLICES = 4u", "SLICES = 3u"), "CONTROL three slices"));
    CHECK(!is_formula(second_build("abs(right.z - position.z) < abs(position.z - left.z)", "abs(right.z - position.z) > abs(position.z - left.z)"),
                      "CONTROL the farther neighbour's normal"));

    // The Exact Depth Samples row: the same formula with its samples' depths between the pixels.
    rays.vbao_exact = 1.f;
    host->BeginScene();
    REQUIRE(ruse::ray_tracing::ShadeGround(&command_list));
    host->EndScene();
    read_settings();
    CHECK(formula_input.settings[29] == 1.f);
    CHECK(is_formula(ReadHost(host, rays.occlusion.host_surface.Get(), 4), "Exact Depth Samples"));
    CHECK(!is_formula(second_build("options.y != 0.f", "options.y > 1.f"), "CONTROL Exact Depth Samples left out"));
    rays.vbao_exact = 0.f;

    // The game's swap chain ending (a D3D9 Reset: addon.cpp's destroy_swapchain): the bridge's and the rays' objects go,
    // and after the next frame's camera pass and mask copy ShadeGround makes them again (the same size here: the same
    // occlusion).
    ruse::ray_tracing::ReleaseHost();
    bridge::Release();
    CHECK(rays.occlusion.host == nullptr && rays.shadows == nullptr && state.output.host == nullptr && !state.camera_valid);
    state.camera_valid = true;
    rays.prepass_depth = reinterpret_cast<uint64_t>(depth_surface.Get());
    rays.ground_mask = reinterpret_cast<uint64_t>(scratch.Get());
    host->BeginScene();
    const bool shaded_again = ruse::ray_tracing::ShadeGround(&command_list);
    host->EndScene();
    CHECK(shaded_again && rays.occlusion.host != nullptr && state.output.host != nullptr);
    if (shaded_again) {
      const bool same = ReadHost(host, rays.occlusion.host_surface.Get(), 4) == occlusion;
      std::printf("GT-VBAO after the objects' release: made again, the same occlusion %d\n", same ? 1 : 0);
      CHECK(same);
    }

    // Bend's ground shadows over the same depth (its march needs no helper), a low sun over +x: the floating plateau
    // shades the ground on its -x side. Its combine reads the march's occlusion, which D3D11 bound as null while the
    // march still held it as its output (no pixel shadowed then).
    ruse::ray_tracing::ReleaseHost();
    rays.bend = true;
    rays.toward_sun = {0.894427f, 0.f, 0.447214f};
    rays.prepass_depth = reinterpret_cast<uint64_t>(depth_surface.Get());
    rays.ground_mask = reinterpret_cast<uint64_t>(scratch.Get());
    host->BeginScene();
    const bool bent = ruse::ray_tracing::ShadeGround(&command_list);
    host->EndScene();
    CHECK(bent);
    if (bent) {
      const std::vector<uint8_t> visibility = ReadHost(host, rays.visibility.host_surface.Get(), 4);
      size_t shadowed = 0;
      size_t lit = 0;
      size_t in_shadow = 0;
      size_t shadowed_in = 0;
      size_t beside_plateau = 0;  // of the shadowed pixels outside the shadow: within BESIDE pixels of the plateau's
      size_t near_edge = 0;       // within 5 % of the ground's edge
      double lowest = 1;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
          const GroundHit hit = HitGround(inverse, ground, x, y);
          if (on_plateau[index] != 0 || hit.inside < 0.01) continue;
          const double rise = (plateau.height - ground.height) / rays.toward_sun[2];
          const double margin = 0.02 * (plateau.box_max[0] - plateau.box_min[0]);
          const double sun_x = hit.point[0] + (rise * rays.toward_sun[0]);
          const double sun_y = hit.point[1] + (rise * rays.toward_sun[1]);
          const bool blocked = sun_x > plateau.box_min[0] + margin && sun_x < plateau.box_max[0] - margin && sun_y > plateau.box_min[1] + margin
                               && sun_y < plateau.box_max[1] - margin;
          const double value = Float(visibility, index);
          lowest = std::min(lowest, value);
          if (blocked) ++in_shadow;
          if (value < 0.5) {
            ++shadowed;
            if (blocked) {
              ++shadowed_in;
            } else {
              if (within_beside[index] != 0) {
                ++beside_plateau;
              }
              if (hit.inside < 0.05) ++near_edge;
            }
          }
          if (value > 0.99) ++lit;
        }
      }
      // RTX 5090 2026-11-16 at 256 x 144: 41-43 shadowed, lowest 0; the passes' old order: 0, lowest 1. Of them only 2-3
      // lay in the plateau's shadow (1,294 pixels): the ray passed under the floating sheet between two pixels, past the
      // surface's thickness; the rest single pixels on open ground. At 4K (2026-12-01) its steps find it: 256,365 of
      // 291,530 (87.9 %), 2,239 beside it (0.77 % of the shadow), 0 near the ground's edge. The bars: 80 % of the
      // shadow, at most 2 % of it beside, at most 0.01 % of the lit ground near the edge (8 points, 2.6x and ~100
      // pixels over the 4K numbers).
      std::printf("Bend: ground pixels shadowed %zu (%zu of %zu in the plateau's shadow; outside it %zu beside the "
                  "plateau, %zu near the ground's edge), lit %zu, lowest visibility %.3f\n",
                  shadowed, shadowed_in, in_shadow, beside_plateau, near_edge, lit, lowest);
      CHECK(lit > 1000 * SCENE_AREA);
      CHECK(in_shadow > 1000 * SCENE_AREA && shadowed_in * 100 >= in_shadow * 80);
      CHECK(beside_plateau * 100 <= in_shadow * 2 && near_edge * 10000 <= lit);
    }

    // 6b. The screen-space rows over O1's start depth.
    {
      ruse::ray_tracing::ReleaseHost();
      const ComPtr<IDirect3DTexture9> ground_only = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL);
      const ComPtr<IDirect3DTexture9> main_depth_a = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL);
      const ComPtr<IDirect3DTexture9> debug_target = MakeTarget(host, D3DFMT_A16B16G16R16F);
      REQUIRE(ground_only != nullptr && main_depth_a != nullptr && debug_target != nullptr);
      const ComPtr<IDirect3DSurface9> ground_only_surface = Level(ground_only.Get());
      const ComPtr<IDirect3DSurface9> main_depth_a_surface = Level(main_depth_a.Get());
      bridge::OnInitDepthView(&host_device, {reinterpret_cast<uint64_t>(ground_only.Get())}, reshade::api::resource_usage::depth_stencil,
                              reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                              {reinterpret_cast<uint64_t>(ground_only_surface.Get())});
      // Camera B: the world 500 units along +x in its view (about 90 pixels here).
      Matrix view_projection_b = view_projection;
      for (size_t row = 0; row < 4; ++row) view_projection_b[(row * 4) + 3] += view_projection[row * 4] * 500.0;
      const std::array<float, 16> camera_b = ToFloat(view_projection_b);
      const std::array<float, 16> inverse_b_float = ToFloat(Inverse(ToDouble(camera_b)));
      const Matrix inverse_b = ToDouble(inverse_b_float);
      const auto draw_depth = [&](IDirect3DSurface9* depth, const std::array<float, 16>& camera, bool with_plateau) {
        host->SetRenderTarget(0, scratch_surface.Get());
        host->SetDepthStencilSurface(depth);
        REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0)));
        DrawGround(host, ground_draw, flat_ps.Get(), ground, &camera, camera);
        if (with_plateau) DrawGround(host, ground_draw, flat_ps.Get(), plateau, &camera, camera);
        host->SetDepthStencilSurface(nullptr);
      };
      const auto shade = [&] {
        host->BeginScene();
        const bool shaded = ruse::ray_tracing::ShadeGround(&command_list);
        host->EndScene();
        return shaded;
      };
      // GT-VBAO's mean on open ground and beside the plateau, Bend's shadowed ground pixels: test 6's measures in a camera.
      struct GroundStats {
        double open_mean = 0;
        double beside_mean = 0;
        size_t beside = 0;
        size_t shadowed = 0;
        size_t in_shadow = 0;  // where the plateau blocks the sun (rays.toward_sun), 2 % inside its edges
        size_t shadowed_in = 0;
      };
      const auto measure = [&](const Matrix& camera_inverse) {
        const std::vector<uint8_t> occlusion = ReadHost(host, rays.occlusion.host_surface.Get(), 4);
        const std::vector<uint8_t> visibility = ReadHost(host, rays.visibility.host_surface.Get(), 4);
        std::vector<uint8_t> plateau_pixels(static_cast<size_t>(WIDTH) * HEIGHT);
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) plateau_pixels[(y * WIDTH) + x] = HitGround(camera_inverse, plateau, x, y).inside > -0.01 ? 1 : 0;
        }
        const std::vector<uint8_t> plateau_within_open = near_marked(plateau_pixels, OPEN);
        const std::vector<uint8_t> plateau_within_beside = near_marked(plateau_pixels, BESIDE);
        GroundStats stats;
        size_t open = 0;
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
            const GroundHit hit = HitGround(camera_inverse, ground, x, y);
            if (plateau_pixels[index] != 0 || hit.inside < 0.01) continue;
            const double rise = (plateau.height - ground.height) / rays.toward_sun[2];
            const double margin = 0.02 * (plateau.box_max[0] - plateau.box_min[0]);
            const double sun_x = hit.point[0] + (rise * rays.toward_sun[0]);
            const double sun_y = hit.point[1] + (rise * rays.toward_sun[1]);
            const bool blocked = sun_x > plateau.box_min[0] + margin && sun_x < plateau.box_max[0] - margin && sun_y > plateau.box_min[1] + margin
                                 && sun_y < plateau.box_max[1] - margin;
            if (blocked) ++stats.in_shadow;
            if (Float(visibility, index) < 0.5) {
              ++stats.shadowed;
              if (blocked) ++stats.shadowed_in;
            }
            if (plateau_within_open[index] == 0) {
              ++open;
              stats.open_mean += Float(occlusion, index);
            } else if (plateau_within_beside[index] != 0) {
              ++stats.beside;
              stats.beside_mean += Float(occlusion, index);
            }
          }
        }
        stats.open_mean /= static_cast<double>(std::max<size_t>(open, 1));
        stats.beside_mean /= static_cast<double>(std::max<size_t>(stats.beside, 1));
        return stats;
      };
      // Frame A: the pre-pass's depth the ground alone, the plateau only in the main depth.
      rays.bend = true;
      draw_depth(ground_only_surface.Get(), VIEW_PROJECTION, false);
      draw_depth(main_depth_a_surface.Get(), VIEW_PROJECTION, true);
      rays.prepass_depth = reinterpret_cast<uint64_t>(ground_only_surface.Get());
      rays.ground_mask = reinterpret_cast<uint64_t>(scratch.Get());
      const bool shaded_a = shade();
      REQUIRE(shaded_a);
      const GroundStats before = measure(inverse);
      // The bloom: the bridge's prepare pass writes the main depth into its shared depth, OnBloom keeps it.
      const std::array<IDirect3DSurface9*, 1> shared_depth = {state.depth.host_surface.Get()};
      const std::array<IDirect3DBaseTexture9*, 1> main_source = {main_depth_a.Get()};
      host->BeginScene();
      bridge::DrawQuad(host, shared_depth, rays.depth_copy.Get(), main_source, {});
      host->EndScene();
      bridge::WaitHost(host);
      state.depth_frame = state.frame;
      ruse::ray_tracing::OnBloom(&command_list);
      const bool kept = rays.kept_frame == state.frame;
      {
        // The kept depth against the CPU's plateau in camera A (the main depth's).
        const std::vector<uint8_t> shared = ReadProxy(devices, state.depth.proxy.Get(), 4);
        const std::vector<uint8_t> kept_pixels = ReadProxy(devices, rays.kept_depth.Get(), 4);
        size_t inner = 0;
        size_t shared_plateau = 0;
        size_t kept_plateau = 0;
        double kept_sum = 0;
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            const GroundHit on_plateau = HitGround(inverse, plateau, x, y);
            if (on_plateau.inside < 0.05) continue;
            std::array<double, 4> clip = {};
            for (size_t row = 0; row < 4; ++row) {
              for (size_t k = 0; k < 4; ++k) clip[row] += view_projection[(row * 4) + k] * on_plateau.point[k];
            }
            const double want = clip[2] / clip[3];
            const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
            ++inner;
            if (std::abs(Float(shared, index) - want) < 1e-4) ++shared_plateau;
            if (std::abs(Float(kept_pixels, index) - want) < 1e-4) ++kept_plateau;
            kept_sum += Float(kept_pixels, index) - want;
          }
        }
        std::printf("O1 kept depth (camera A): plateau in the shared depth %zu, in the kept %zu of %zu (mean kept - plateau %.2e); jitter A %.3f %.3f, "
                    "ready %d\n",
                    shared_plateau, kept_plateau, inner, kept_sum / static_cast<double>(std::max<size_t>(inner, 1)), rays.kept_jitter[0],
                    rays.kept_jitter[1], state.ready ? 1 : 0);
      }
      // Frame B, from camera B (its inverse in c4-c7, camera A's view-projection as last frame's).
      bridge::OnPresent(host);
      state.jitter = {};
      std::ranges::copy(inverse_b_float, state.camera.begin() + 16);
      std::ranges::copy(VIEW_PROJECTION, state.camera.begin());
      draw_depth(ground_only_surface.Get(), camera_b, false);
      const bool shaded_b = shade();
      REQUIRE(shaded_b);
      const GroundStats after = measure(inverse_b);
      // The start depth against the CPU's: the plateau's depth or the ground's, whichever the pixel's value is nearer.
      const std::vector<uint8_t> start = ReadProxy(devices, rays.start_depth.Get(), 4);
      const auto depth_at = [&](const Vector& point) {
        std::array<double, 4> clip = {};
        for (size_t row = 0; row < 4; ++row) {
          for (size_t k = 0; k < 4; ++k) clip[row] += view_projection_b[(row * 4) + k] * point[k];
        }
        return clip[2] / clip[3];
      };
      size_t plateau_inner = 0;
      size_t plateau_right = 0;
      size_t ground_open = 0;
      size_t ground_right = 0;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const GroundHit on_plateau = HitGround(inverse_b, plateau, x, y);
          const GroundHit on_ground = HitGround(inverse_b, ground, x, y);
          if (on_ground.inside < 0.02) continue;
          const double measured = Float(start, (static_cast<size_t>(y) * WIDTH) + x);
          const bool nearer_plateau = std::abs(measured - depth_at(on_plateau.point)) < std::abs(measured - depth_at(on_ground.point));
          if (on_plateau.inside > 0.05) {
            ++plateau_inner;
            if (nearer_plateau) ++plateau_right;
          } else if (on_plateau.inside < -0.1) {
            ++ground_open;
            if (!nearer_plateau) ++ground_right;
          }
        }
      }
      std::printf("O1 start depth (camera moved): kept %d; plateau %zu of %zu inner pixels, ground %zu of %zu open pixels\n", kept ? 1 : 0, plateau_right,
                  plateau_inner, ground_right, ground_open);
      std::printf("Screen-space rows, the plateau in the main depth alone: GT-VBAO beside it %.4f (open %.4f) before, %.4f (open %.4f) from O1's "
                  "start depth; Bend's shadowed ground pixels %zu before (%zu of %zu in the plateau's shadow), %zu after (%zu of %zu)\n",
                  before.beside_mean, before.open_mean, after.beside_mean, after.open_mean, before.shadowed, before.shadowed_in, before.in_shadow,
                  after.shadowed, after.shadowed_in, after.in_shadow);
      CHECK(kept && plateau_inner > 500 * SCENE_AREA && plateau_right * 100 >= plateau_inner * 95
            && ground_right * 100 >= ground_open * 99);
      // Before (the pre-pass's depth: the terrain alone): no darkening beside it (the control); after: GT-VBAO's. Bend's
      // plateau shadow as in test 6: 85 % of it after (4K 2026-12-01: 255,096 of 274,210, 93.0 %; 8 points under), and
      // the same bar fails before (the control: 0 of 291,530).
      CHECK(before.beside > 100 * SCENE_AREA && after.beside > 100 * SCENE_AREA && after.beside_mean < before.beside_mean - 0.03
            && after.beside_mean < after.open_mean - 0.03);
      CHECK(after.in_shadow > 1000 * SCENE_AREA && after.shadowed_in * 100 >= after.in_shadow * 85);
      CHECK(before.in_shadow > 1000 * SCENE_AREA && before.shadowed_in * 100 < before.in_shadow * 85);

      // The Ground Debug View over the scene (here a frame-sized RGBA16F target): the occlusion, the visibility, and
      // magenta for the ground mask (not copied this frame).
      state.pixel_texture_0 = reinterpret_cast<uint64_t>(debug_target.Get());
      const ComPtr<IDirect3DSurface9> debug_surface = Level(debug_target.Get());
      size_t shown_wrong = 0;
      for (const auto& [view, source] : {std::pair{3.f, rays.occlusion.host_surface.Get()}, std::pair{2.f, rays.visibility.host_surface.Get()}}) {
        rays.debug_view = view;
        ruse::ray_tracing::OnBloom(&command_list);
        const std::vector<uint8_t> expected = ReadHost(host, source, 4);
        const std::vector<uint8_t> shown = ReadHost(host, debug_surface.Get(), 8);
        for (size_t index = 0; index < static_cast<size_t>(WIDTH) * HEIGHT; ++index) {
          if (std::abs(Half(shown, index * 4) - Float(expected, index)) > 2e-3 || std::abs(Half(shown, (index * 4) + 1) - Float(expected, index)) > 2e-3) {
            ++shown_wrong;
          }
        }
      }
      rays.debug_view = 1.f;
      ruse::ray_tracing::OnBloom(&command_list);
      const std::vector<uint8_t> magenta = ReadHost(host, debug_surface.Get(), 8);
      size_t magenta_wrong = 0;
      for (size_t index = 0; index < static_cast<size_t>(WIDTH) * HEIGHT; ++index) {
        if (std::abs(Half(magenta, index * 4) - 0.6f) > 2e-3 || Half(magenta, (index * 4) + 1) != 0.f) ++magenta_wrong;
      }
      std::printf("Ground Debug View: occlusion and visibility shown, %zu pixels wrong; magenta without a mask copy, %zu wrong\n", shown_wrong, magenta_wrong);
      CHECK(shown_wrong == 0 && magenta_wrong == 0);
      rays.debug_view = 0.f;
      state.pixel_texture_0 = 0;
      std::ranges::copy(inverse_float, state.camera.begin() + 16);
    }

    // 6c. Bend over solid casters.
    {
      ruse::ray_tracing::ReleaseHost();
      rays.bend = true;
      rays.toward_sun = {0.894427f, 0.f, 0.447214f};
      const ComPtr<IDirect3DTexture9> box_depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL);
      const ComPtr<IDirect3DTexture9> main_box_depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL);
      REQUIRE(box_depth != nullptr && main_box_depth != nullptr);
      const ComPtr<IDirect3DSurface9> box_depth_surface = Level(box_depth.Get());
      const ComPtr<IDirect3DSurface9> main_box_depth_surface = Level(main_box_depth.Get());
      bridge::OnInitDepthView(&host_device, {reinterpret_cast<uint64_t>(box_depth.Get())}, reshade::api::resource_usage::depth_stencil,
                              reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                              {reinterpret_cast<uint64_t>(box_depth_surface.Get())});
      rays.prepass_depth = reinterpret_cast<uint64_t>(box_depth_surface.Get());
      rays.ground_mask = reinterpret_cast<uint64_t>(scratch.Get());
      const ComPtr<ID3DBlob> box_code = Compile(BENDBOX_VS, "vs_3_0");
      ComPtr<IDirect3DVertexShader9> box_vs;
      REQUIRE(SUCCEEDED(host->CreateVertexShader(static_cast<const DWORD*>(box_code->GetBufferPointer()), box_vs.GetAddressOf())));
      struct Box {
        std::array<double, 3> low;
        std::array<double, 3> high;
      };
      const double size_x = ground.box_max[0] - ground.box_min[0];
      const double size_y = ground.box_max[1] - ground.box_min[1];
      const std::array<Box, 2> boxes = {{
          {.low = {ground.box_min[0] + (0.25 * size_x), ground.box_min[1] + (0.25 * size_y), ground.height},
           .high = {ground.box_max[0] - (0.25 * size_x), ground.box_max[1] - (0.25 * size_y), ground.height + 1000.0}},
          {.low = {ground.box_min[0] + (0.08 * size_x) - 300.0, ground.box_min[1] + (0.5 * size_y) - 150.0, ground.height},
           .high = {ground.box_min[0] + (0.08 * size_x) + 300.0, ground.box_min[1] + (0.5 * size_y) + 150.0, ground.height + 300.0}},
      }};
      // The parameter where a ray (origin, direction) enters `box` grown by `grow` (shrunk when negative), -1 if it misses.
      const auto enter = [](const std::array<double, 3>& origin, const std::array<double, 3>& direction, const Box& box, double grow) {
        double entry = 0;
        double leave = 1e30;
        for (size_t axis = 0; axis < 3; ++axis) {
          const double low = box.low[axis] - grow;
          const double high = box.high[axis] + grow;
          if (std::abs(direction[axis]) < 1e-12) {
            if (origin[axis] < low || origin[axis] > high) return -1.0;
            continue;
          }
          const double a = (low - origin[axis]) / direction[axis];
          const double b = (high - origin[axis]) / direction[axis];
          entry = std::max(entry, std::min(a, b));
          leave = std::min(leave, std::max(a, b));
        }
        return entry <= leave ? entry : -1.0;
      };
      // The ground and (with_boxes) the boxes into `depth`.
      const auto draw_scene = [&](IDirect3DSurface9* depth, bool with_boxes) {
        host->SetRenderTarget(0, scratch_surface.Get());
        host->SetDepthStencilSurface(depth);
        REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0)));
        host->SetRenderState(D3DRS_ZENABLE, TRUE);
        host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        DrawGround(host, ground_draw, flat_ps.Get(), ground, &VIEW_PROJECTION, VIEW_PROJECTION);
        host->SetVertexShader(box_vs.Get());
        host->SetPixelShader(flat_ps.Get());
        host->SetFVF(D3DFVF_XYZ);
        host->SetVertexShaderConstantF(0, VIEW_PROJECTION.data(), 4);
        host->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        for (const Box& box : boxes) {
          if (!with_boxes) break;
          std::array<std::array<float, 3>, 8> corners = {};
          for (size_t index = 0; index < 8; ++index) {
            corners[index] = {static_cast<float>((index & 1) != 0 ? box.high[0] : box.low[0]), static_cast<float>((index & 2) != 0 ? box.high[1] : box.low[1]),
                              static_cast<float>((index & 4) != 0 ? box.high[2] : box.low[2])};
          }
          // The top and the four walls, two triangles each (corner index bits: x 1, y 2, z 4).
          constexpr std::array<int, 30> FACES = {4, 5, 6, 6, 5, 7, 0, 2, 4, 4, 2, 6, 1, 5, 3, 3, 5, 7, 0, 4, 1, 1, 4, 5, 2, 3, 6, 6, 3, 7};
          std::vector<float> vertices;
          for (const int index : FACES) vertices.insert(vertices.end(), corners[index].begin(), corners[index].end());
          host->BeginScene();
          host->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 10, vertices.data(), 3 * sizeof(float));
          host->EndScene();
        }
        host->SetDepthStencilSurface(nullptr);
      };
      // ShadeGround with its own Bend window (SurfaceThickness): at 3840 wide the game's (at 256 x 144 this case also ran it
      // 15 times as wide, its width in pixels at 4K).
      const auto shade = [&] {
        host->BeginScene();
        const bool bent = ruse::ray_tracing::ShadeGround(&command_list);
        host->EndScene();
        REQUIRE(bent);
      };
      struct BendCount {
        std::array<size_t, 2> in_shadow = {};
        std::array<size_t, 2> shadowed_in = {};
        size_t lit_ground = 0;
        size_t stray = 0;
      };
      const auto count_case = [&](const char* name, bool with_boxes) {
        const std::vector<uint8_t> visibility = ReadHost(host, rays.visibility.host_surface.Get(), 4);
        const std::array<double, 3> sun = {rays.toward_sun[0], rays.toward_sun[1], rays.toward_sun[2]};
        BendCount count;
        std::vector<uint8_t> picture(static_cast<size_t>(WIDTH) * HEIGHT * 3);
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
            const double value = Float(visibility, index);
            uint8_t* pixel = picture.data() + (index * 3);
            const auto grey = static_cast<uint8_t>(std::clamp(value, 0.0, 1.0) * 200.0);
            pixel[0] = grey;
            pixel[1] = grey;
            pixel[2] = grey;
            const GroundHit hit = HitGround(inverse, ground, x, y);
            if (hit.inside < 0.01) continue;
            const Vector eye_point = Unproject(inverse, (2.0 * x / WIDTH) - 1.0, 1.0 - (2.0 * y / HEIGHT), 0);
            const std::array<double, 3> view = {hit.point[0] - eye_point[0], hit.point[1] - eye_point[1], hit.point[2] - eye_point[2]};
            bool covered = false;
            for (const Box& box : boxes) {
              const double entry = enter({eye_point[0], eye_point[1], eye_point[2]}, view, box, 0.0);
              covered = covered || (with_boxes && entry >= 0.0 && entry < 1.0);
            }
            if (covered) {
              pixel[2] = 255;
              continue;
            }
            const std::array<double, 3> start = {hit.point[0], hit.point[1], hit.point[2]};
            bool lit = true;
            for (size_t which = 0; which < boxes.size() && with_boxes; ++which) {
              const Box& box = boxes[which];
              const double smallest = std::min({box.high[0] - box.low[0], box.high[1] - box.low[1], box.high[2] - box.low[2]});
              if (enter(start, sun, box, -std::min(150.0, 0.25 * smallest)) > 0.0) {
                ++count.in_shadow[which];
                pixel[0] = 255;
                if (value < 0.5) ++count.shadowed_in[which];
              }
              lit = lit && enter(start, sun, box, 150.0) < 0.0;
            }
            if (!lit) continue;
            ++count.lit_ground;
            if (value >= 0.5) continue;
            ++count.stray;
            pixel[0] = 255;
            pixel[1] = 255;
            pixel[2] = 0;
          }
        }
        if (std::FILE* file = std::fopen(std::format("bend_6c_{}.ppm", name).c_str(), "wb"); file != nullptr) {
          std::fprintf(file, "P6\n%u %u\n255\n", WIDTH, HEIGHT);
          std::fwrite(picture.data(), 1, picture.size(), file);
          std::fclose(file);
        }
        std::printf("Bend over solid casters (%s): the building's shadow %zu of %zu pixels, the tank's %zu of %zu; lit ground %zu, %zu of them "
                    "shadowed\n",
                    name, count.shadowed_in[0], count.in_shadow[0], count.shadowed_in[1], count.in_shadow[1], count.lit_ground, count.stray);
        return count;
      };
      draw_scene(box_depth_surface.Get(), false);
      shade();
      const BendCount alone = count_case("ground", false);
      draw_scene(box_depth_surface.Get(), true);
      shade();
      const BendCount solid = count_case("boxes", true);
      // O1: frame A's pre-pass depth the ground alone, the boxes only in its main depth (the bridge's prepare pass writes
      // it at the bloom, OnBloom keeps it); frame B, the same camera: Bend over the kept depth reprojected over the ground.
      draw_scene(box_depth_surface.Get(), false);
      draw_scene(main_box_depth_surface.Get(), true);
      shade();
      const std::array<IDirect3DSurface9*, 1> shared_depth = {state.depth.host_surface.Get()};
      const std::array<IDirect3DBaseTexture9*, 1> main_source = {main_box_depth.Get()};
      host->BeginScene();
      bridge::DrawQuad(host, shared_depth, rays.depth_copy.Get(), main_source, {});
      host->EndScene();
      bridge::WaitHost(host);
      state.depth_frame = state.frame;
      ruse::ray_tracing::OnBloom(&command_list);
      REQUIRE(rays.kept_frame == state.frame);
      bridge::OnPresent(host);
      state.jitter = {};
      draw_scene(box_depth_surface.Get(), false);
      shade();
      const BendCount kept = count_case("o1", true);
      // The ground alone: no shadowed pixel (Bend's IgnoreEdgePixels: before it, 46-48 single pixels at 256 x 144, the far
      // rows' depth steps taken as edges). The boxes: the building's shadow nearly whole at the game's window, as much over
      // O1's start depth (OnBloom's hand-off: without it 0); the tank's in both. 4K (RTX 5090 2026-12-01): the
      // building's 101,927 of 101,927, the tank's 686 of 686 in both, 6 of 861,068 lit ground pixels shadowed. The
      // bars: the building's 98 % (O1's 99 % of the boxes' case), the tank's 95 % (34 of its pixels), at most 0.01 %
      // of the lit ground (86 pixels, ~14x the 4K count).
      CHECK(alone.lit_ground > 5000 * SCENE_AREA && alone.stray == 0);
      CHECK(solid.in_shadow[0] > 400 * SCENE_AREA && solid.shadowed_in[0] * 100 >= solid.in_shadow[0] * 98);
      CHECK(solid.in_shadow[1] > 0 && solid.shadowed_in[1] * 100 >= solid.in_shadow[1] * 95);
      CHECK(kept.in_shadow == solid.in_shadow && kept.shadowed_in[0] * 100 >= solid.shadowed_in[0] * 99
            && kept.shadowed_in[1] * 100 >= kept.in_shadow[1] * 95);
      CHECK(solid.stray * 10000 <= solid.lit_ground && kept.stray * 10000 <= kept.lit_ground);
    }
    rays.bend = false;

    // 6d. The game's shadow-map reader on a 1024 map.
    {
      const std::vector<uint8_t> mask_code = ReadFile(census + R"(\0x8588D239.ps_3_0.cso)");
      REQUIRE(!mask_code.empty());
      ComPtr<IDirect3DPixelShader9> mask_ps;
      REQUIRE(SUCCEEDED(host->CreatePixelShader(reinterpret_cast<const DWORD*>(mask_code.data()), mask_ps.GetAddressOf())));
      const ComPtr<ID3DBlob> ramp_code = Compile(LIGHT_RAMP_VS, "vs_3_0");
      ComPtr<IDirect3DVertexShader9> ramp_vs;
      REQUIRE(SUCCEEDED(host->CreateVertexShader(static_cast<const DWORD*>(ramp_code->GetBufferPointer()), ramp_vs.GetAddressOf())));
      // G16R16 (red the filtered term: 1; green the occluder's depth): a disc of radius 0.25 around the map's centre at
      // depth 0.3, far (1) elsewhere; `stretch` 2: the disc where a reader doubling the map's UVs finds it.
      const auto make_map = [&](UINT size, double stretch) {
        ComPtr<IDirect3DTexture9> staging;
        REQUIRE(SUCCEEDED(host->CreateTexture(size, size, 1, 0, D3DFMT_G16R16, D3DPOOL_SYSTEMMEM, staging.GetAddressOf(), nullptr)));
        D3DLOCKED_RECT locked = {};
        REQUIRE(SUCCEEDED(staging->LockRect(0, &locked, nullptr, 0)));
        for (UINT y = 0; y < size; ++y) {
          auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(locked.pBits) + (static_cast<size_t>(y) * locked.Pitch));
          for (UINT x = 0; x < size; ++x) {
            const double u = (((x + 0.5) / size) * stretch) - 0.5;
            const double v = (((y + 0.5) / size) * stretch) - 0.5;
            const uint32_t depth = ((u * u) + (v * v) < 0.0625) ? static_cast<uint32_t>(0.3 * 65535.0) : 0xFFFFu;
            row[x] = 0xFFFFu | (depth << 16);
          }
        }
        staging->UnlockRect(0);
        ComPtr<IDirect3DTexture9> map;
        REQUIRE(SUCCEEDED(host->CreateTexture(size, size, 1, 0, D3DFMT_G16R16, D3DPOOL_DEFAULT, map.GetAddressOf(), nullptr)));
        REQUIRE(SUCCEEDED(host->UpdateTexture(staging.Get(), map.Get())));
        return map;
      };
      const ComPtr<IDirect3DTexture9> mask_target = MakeTarget(host, D3DFMT_A16B16G16R16F);
      REQUIRE(mask_target != nullptr);
      const ComPtr<IDirect3DSurface9> mask_surface = Level(mask_target.Get());
      // The shader's shadow term (oC0.x) over the ramp, as the game samples its map (bilinear, clamped).
      const auto shadow_term = [&](IDirect3DTexture9* map) {
        host->SetRenderTarget(0, mask_surface.Get());
        host->SetDepthStencilSurface(nullptr);
        for (const auto [state_type, value] :
             {std::pair{D3DRS_ZENABLE, DWORD{FALSE}}, std::pair{D3DRS_STENCILENABLE, DWORD{FALSE}}, std::pair{D3DRS_ALPHATESTENABLE, DWORD{FALSE}},
              std::pair{D3DRS_ALPHABLENDENABLE, DWORD{FALSE}}, std::pair{D3DRS_SCISSORTESTENABLE, DWORD{FALSE}},
              std::pair{D3DRS_CULLMODE, DWORD{D3DCULL_NONE}}, std::pair{D3DRS_COLORWRITEENABLE, DWORD{0xF}}}) {
          host->SetRenderState(state_type, value);
        }
        host->SetVertexShader(ramp_vs.Get());
        host->SetPixelShader(mask_ps.Get());
        host->SetFVF(D3DFVF_XYZ);
        constexpr std::array<float, 4> RENDER_DT = {1.f, 1.f, 1.f, 1.f};  // c0 uniRenderDt (the motion's)
        host->SetPixelShaderConstantF(0, RENDER_DT.data(), 1);
        host->SetTexture(0, map);
        host->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        host->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        host->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        host->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        host->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        constexpr std::array<float, 18> QUAD = {-1.f, -1.f, 0.f, -1.f, 1.f, 0.f, 1.f, -1.f, 0.f, 1.f, -1.f, 0.f, -1.f, 1.f, 0.f, 1.f, 1.f, 0.f};
        host->BeginScene();
        REQUIRE(SUCCEEDED(host->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, QUAD.data(), 3 * sizeof(float))));
        host->EndScene();
        host->SetTexture(0, nullptr);
        const std::vector<uint8_t> pixels = ReadHost(host, mask_surface.Get(), 8);
        std::vector<float> term(static_cast<size_t>(WIDTH) * HEIGHT);
        for (size_t index = 0; index < term.size(); ++index) term[index] = Half(pixels, index * 4);
        return term;
      };
      const std::vector<float> at_2048 = shadow_term(make_map(2048, 1.0).Get());
      const std::vector<float> at_1024 = shadow_term(make_map(1024, 1.0).Get());
      const std::vector<float> stretched = shadow_term(make_map(1024, 2.0).Get());
      const auto shadowed = [](const std::vector<float>& term) { return std::ranges::count_if(term, [](float value) { return value < 0.5f; }); };
      const auto differing = [](const std::vector<float>& a, const std::vector<float>& b) {
        size_t count = 0;
        for (size_t index = 0; index < a.size(); ++index) count += (std::abs(a[index] - b[index]) > 0.5f) ? 1u : 0u;
        return count;
      };
      const size_t edge = differing(at_2048, at_1024);
      const size_t control = differing(at_2048, stretched);
      std::printf("Shadow map at 1024: the mask shader's shadowed pixels %td at 2048, %td at 1024 (%zu pixels differ); stretched control %td "
                  "(%zu differ)\n",
                  shadowed(at_2048), shadowed(at_1024), edge, shadowed(stretched), control);
      const auto shadowed_2048 = static_cast<size_t>(shadowed(at_2048));
      CHECK(shadowed_2048 > 5000 * SCENE_AREA && edge * 100 <= shadowed_2048 && control > 2000 * SCENE_AREA);
    }

    // 10. The trace point (GT-VBAO alone as its ground row).
    ruse::ray_tracing::ReleaseHost();
    const ComPtr<IDirect3DTexture9> main_target = MakeTarget(host, D3DFMT_A2R10G10B10);
    const ComPtr<IDirect3DTexture9> main_depth = MakeTarget(host, INTZ, D3DUSAGE_DEPTHSTENCIL);
    REQUIRE(main_target != nullptr && main_depth != nullptr);
    const ComPtr<IDirect3DSurface9> main_surface = Level(main_target.Get());
    const ComPtr<IDirect3DSurface9> main_depth_surface = Level(main_depth.Get());
    bridge::OnInitDepthView(&host_device, {reinterpret_cast<uint64_t>(main_depth.Get())}, reshade::api::resource_usage::depth_stencil,
                            reshade::api::resource_view_desc(reshade::api::resource_view_type::texture_2d, reshade::api::format::intz, 0, 1, 0, 1),
                            {reinterpret_cast<uint64_t>(main_depth_surface.Get())});
    const auto prepass_depth = reinterpret_cast<uint64_t>(depth_surface.Get());
    const float far_depth = 1.f;
    // A frame's pre-pass as the game draws it: its target and depth bound, the camera pass, the mask's copy, then the
    // main pass's target bound with `main_depth_handle`.
    const auto prepass = [&](uint64_t main_depth_handle) {
      bridge::OnPresent(host);
      rays.sun_frame = state.frame;  // the sun's shaders aren't drawn here
      state.render_target = reinterpret_cast<uint64_t>(scratch_surface.Get());
      state.depth_stencil = prepass_depth;
      ruse::ray_tracing::OnCameraPass();
      ruse::ray_tracing::OnCopyTextureRegion(&command_list, {state.render_target}, 0, nullptr, {reinterpret_cast<uint64_t>(scratch.Get())}, 0, nullptr,
                                             reshade::api::filter_mode::min_mag_mip_linear);
      state.render_target = reinterpret_cast<uint64_t>(main_surface.Get());
      state.depth_stencil = main_depth_handle;
    };
    const auto main_draw = [&] {
      host->BeginScene();
      ruse::ray_tracing::OnSceneDraw(&command_list);
      host->EndScene();
    };
    const auto occlusion_now = [&] { return ReadHost(host, rays.occlusion.host_surface.Get(), 4); };
    // The game's AA off: one depth for both passes, the main pass's draws after its clear of it. Its draws never shade
    // (the build of run_rn2_rt_084045 had only them: no trace); its clear (outside a scene here) does once, over the
    // ground's depth; nothing after the clear does again.
    prepass(prepass_depth);
    main_draw();
    const bool drawn_shaded = rays.traced_frame == state.frame;
    // The game's main pass bound: its target and the depth the clear is about to clear (the trace point samples it: its
    // passes unbind it and give it back).
    host->SetRenderTarget(0, main_surface.Get());
    host->SetDepthStencilSurface(depth_surface.Get());
    ruse::ray_tracing::OnClearDepthStencilView(&command_list, {prepass_depth}, &far_depth, nullptr, 0, nullptr);
    const bool cleared_shaded = rays.traced_frame == state.frame && rays.occlusion_frame == state.frame;
    const bool same_at_clear = cleared_shaded && occlusion_now() == occlusion;
    ComPtr<IDirect3DSurface9> bound_target;
    ComPtr<IDirect3DSurface9> bound_depth;
    host->GetRenderTarget(0, bound_target.GetAddressOf());
    host->GetDepthStencilSurface(bound_depth.GetAddressOf());
    CHECK(bound_target == main_surface && bound_depth == depth_surface);
    REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, far_depth, 0)));
    host->SetDepthStencilSurface(nullptr);
    const uint32_t shaded_frame = rays.occlusion_frame;
    ruse::ray_tracing::OnClearDepthStencilView(&command_list, {prepass_depth}, &far_depth, nullptr, 0, nullptr);
    main_draw();
    const bool once = rays.occlusion_frame == shaded_frame && occlusion_now() == occlusion;
    std::printf("Trace point, one depth for both passes: main-pass draw shaded %d, the clear shaded %d (the occlusion test 6's: %d), "
                "nothing after it %d\n", drawn_shaded ? 1 : 0, cleared_shaded ? 1 : 0, same_at_clear ? 1 : 0, once ? 1 : 0);
    CHECK(!drawn_shaded && cleared_shaded && same_at_clear && once);
    // A main pass with its own depth (the B0 trace's layout): the clear of that depth isn't the trace point, its first
    // draw is (the ground's depth drawn again: the clear above took it).
    host->SetRenderTarget(0, scratch_surface.Get());
    host->SetDepthStencilSurface(depth_surface.Get());
    REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, far_depth, 0)));
    host->SetRenderState(D3DRS_ZENABLE, TRUE);
    host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    DrawGround(host, ground_draw, flat_ps.Get(), ground, &VIEW_PROJECTION, VIEW_PROJECTION);
    DrawGround(host, ground_draw, flat_ps.Get(), plateau, &VIEW_PROJECTION, VIEW_PROJECTION);
    host->SetDepthStencilSurface(nullptr);
    const auto own_depth = reinterpret_cast<uint64_t>(main_depth_surface.Get());
    prepass(own_depth);
    ruse::ray_tracing::OnClearDepthStencilView(&command_list, {own_depth}, &far_depth, nullptr, 0, nullptr);
    const bool own_cleared_shaded = rays.traced_frame == state.frame;
    main_draw();
    const bool own_drawn_shaded = rays.traced_frame == state.frame && rays.occlusion_frame == state.frame && occlusion_now() == occlusion;
    std::printf("Trace point, the main pass's own depth: its clear shaded %d, its first draw shaded (the same occlusion) %d\n",
                own_cleared_shaded ? 1 : 0, own_drawn_shaded ? 1 : 0);
    CHECK(!own_cleared_shaded && own_drawn_shaded);
    bridge::OnDestroyDepthView(&host_device, {own_depth});

    // 11. The rays' gate with a helper that never traces (none here: rt_core's Trace answers false).
    struct ProxyQueue : reshade::api::command_queue {
      reshade::api::command_list* list = nullptr;
      uint64_t get_native() const override { return 0; }
      void get_private_data(const uint8_t[16], uint64_t*) const override {}
      void set_private_data(const uint8_t[16], const uint64_t) override {}
      reshade::api::device* get_device() override { return nullptr; }
      reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
      void wait_idle() const override {}
      void flush_immediate_command_list() const override {}
      reshade::api::command_list* get_immediate_command_list() override { return list; }
      void begin_debug_event(const char*, const float[4]) override {}
      void end_debug_event() override {}
      void insert_debug_marker(const char*, const float[4]) override {}
      bool wait(reshade::api::fence, uint64_t) override { return false; }
      bool signal(reshade::api::fence, uint64_t) override { return false; }
      uint64_t get_timestamp_frequency() const override { return 0; }
    } proxy_queue;
    proxy_queue.list = &command_list;
    auto& replay = ruse::replay::state;
    rays.ground = true;
    rays.proxy_queue = &proxy_queue;
    state.ready = true;  // the bridge running, as the rays' rows need it
    replay.enabled = true;
    replay.rays = true;
    replay.recording = true;
    logged.clear();
    // The game's present (rt_core's frame, the replay, this frame's recording as addon.cpp sets it), the pre-pass, then the
    // trace point at the main pass's clear unless `trace_point` is false (a menu, the map table). The shared depth filled
    // with 0.25 before the trace point: true when the trace point's passes copied the ground's depth into it.
    const auto frame = [&](bool trace_point) {
      prepass(prepass_depth);
      ruse::ray_tracing::OnPresent();
      ruse::replay::Replay({});
      replay.recording = ruse::ray_tracing::SceneWanted();
      CHECK(SUCCEEDED(host->ColorFill(state.depth.host_surface.Get(), nullptr, D3DCOLOR_COLORVALUE(0.25f, 0.f, 0.f, 0.f))));
      if (trace_point) {
        ruse::ray_tracing::OnClearDepthStencilView(&command_list, {prepass_depth}, &far_depth, nullptr, 0, nullptr);
      }
      bridge::WaitHost(host);
      const std::vector<uint8_t> shared_depth = ReadHost(host, state.depth.host_surface.Get(), 4);
      bool copied = false;
      for (size_t index = 0; index < shared_depth.size() / 4 && !copied; ++index) copied = std::abs(Float(shared_depth, index) - 0.25f) > 0.01f;
      return copied;
    };
    // GT-VBAO on: its pass each frame whatever the rays do.
    std::vector<uint32_t> tries;
    std::vector<uint32_t> recorded;
    uint32_t occluded = 0;
    const uint32_t first = state.frame + 1;
    rays.rays_frame = first;  // the first try (the game's presents before this test never ran rt_core's frame)
    rays.tried_frame = UINT32_MAX;
    for (uint32_t index = 0; index < 125; ++index) {
      frame(true);
      if (rays.tried_frame == state.frame) tries.push_back(state.frame - first);
      if (replay.recording) recorded.push_back(state.frame - first);
      occluded += (rays.occlusion_frame == state.frame) ? 1u : 0u;
    }
    // A try's own frame and the frame before each later one recorded (the try takes the last frame's draws).
    const bool tries_right = tries == std::vector<uint32_t>{0, 60, 120};
    const bool recorded_right = recorded == std::vector<uint32_t>{0, 59, 60, 119, 120};
    std::printf("Rays' gate, a helper that never traces: %zu tries in 125 frames (frames %u %u %u), %zu frames recorded, GT-VBAO in %u\n",
                tries.size(), tries.empty() ? 0u : tries[0], tries.size() > 1 ? tries[1] : 0u, tries.size() > 2 ? tries[2] : 0u, recorded.size(),
                occluded);
    CHECK(tries_right && recorded_right && occluded == 125);
    // GT-VBAO off: between tries nothing runs (the shared depth untouched), a try copies the ground's depth.
    rays.vbao = false;
    std::vector<uint32_t> copied;
    for (uint32_t index = 125; index < 185; ++index) {
      if (frame(true)) copied.push_back(state.frame - first);
    }
    std::printf("Rays' gate without another ground row: the depth copied in frames %zu (frame %u)\n", copied.size(), copied.empty() ? 0u : copied[0]);
    CHECK(copied == std::vector<uint32_t>{180});
    // A frame due to try without a trace point: no try, the next RAYS_RETRY_FRAMES on; one "not tracing" line in all of
    // it (the first answer; no change after it).
    for (uint32_t index = 185; index < 240; ++index) frame(true);
    REQUIRE(rays.rays_frame == state.frame + 1);
    frame(false);
    const bool skipped = rays.tried_frame != state.frame;
    frame(true);
    const bool pushed = rays.rays_frame == state.frame - 1 + ruse::ray_tracing::RAYS_RETRY_FRAMES && rays.tried_frame != state.frame;
    const auto not_tracing = std::ranges::count_if(logged, [](const std::string& line) { return line.find("[R.U.S.E.] Ray tracing: not tracing") == 0; });
    std::printf("Rays' gate, no trace point at a due frame: no try %d, the next try %u frames on %d; \"not tracing\" lines %td\n", skipped ? 1 : 0,
                ruse::ray_tracing::RAYS_RETRY_FRAMES, pushed ? 1 : 0, not_tracing);
    CHECK(skipped && pushed && not_tracing == 1);
    // Rays Off Above (the map table; the trace camera's eye at 672 m): under a 600 m ceiling no try in 70 frames, nothing
    // recorded, no "not tracing" line; back at 0 m the next frame tries; a line with the eye's height at each change.
    logged.clear();
    rays.rays_ceiling = 600.f;
    size_t high_tries = 0;
    size_t high_recorded = 0;
    for (int index = 0; index < 70; ++index) {
      frame(true);
      high_tries += (rays.tried_frame == state.frame) ? 1u : 0u;
      high_recorded += replay.recording ? 1u : 0u;
    }
    const bool was_above = rays.above_ceiling;
    rays.rays_ceiling = 0.f;
    frame(true);
    const bool back = !rays.above_ceiling && rays.tried_frame == state.frame;
    const auto count_lines = [&](const char* start) {
      return std::ranges::count_if(logged, [start](const std::string& line) { return line.find(start) == 0; });
    };
    const auto ceiling_lines = count_lines("[R.U.S.E.] Rays Off Above");
    std::printf("Rays Off Above 600 m, the eye at 672 m: %zu tries and %zu frames recorded in 70; at 0 m tried at once %d; its lines %td, \"not "
                "tracing\" lines %td\n",
                high_tries, high_recorded, back ? 1 : 0, ceiling_lines, count_lines("[R.U.S.E.] Ray tracing: not tracing"));
    CHECK(was_above && high_tries == 0 && high_recorded == 0 && back && ceiling_lines == 2 && count_lines("[R.U.S.E.] Ray tracing: not tracing") == 0);
    // Rays Replace Shadow Maps' skip (SkipsShadowMapDraw), its conditions, the target set as learned (learning asks the
    // bound pixel shader's hash: the mock list has none): its draws skipped while last frame's rays were shown, this
    // frame's recording whole and the eye under Rays Off Above; none into another target, with another viewport, with the row
    // off or without the object shadows (the object shaders read the map then). The forests' two sprite shaders stay in the
    // map under all of them.
    {
      GameList game_list;
      game_list.Bind(0x134D3279u);
      rays.replace_maps = 1.f;
      rays.objects = true;
      state.render_target = reinterpret_cast<uint64_t>(scratch_surface.Get());
      state.viewport = {0.f, 0.f, 2048.f, 2048.f};
      const auto skips = [&] { return ruse::ray_tracing::SkipsShadowMapDraw(&game_list); };
      rays.shadow_map_target = state.render_target;
      rays.shadow_map_viewport = state.viewport;
      rays.visibility_frame = state.frame - 1;
      replay.previous_whole = true;
      const bool skipped_draw = skips();
      size_t kept_draws = 0;
      const auto kept_when = [&](auto* field, auto value) {
        const auto old = *field;
        *field = value;
        kept_draws += skips() ? 0u : 1u;
        *field = old;
      };
      kept_when(&rays.visibility_frame, state.frame - 2);
      kept_when(&replay.previous_whole, false);
      kept_when(&rays.above_ceiling, true);
      kept_when(&state.render_target, reinterpret_cast<uint64_t>(main_surface.Get()));
      kept_when(&state.viewport, std::array<float, 4>{0.f, 0.f, 512.f, 512.f});  // the water simulation's
      kept_when(&rays.replace_maps, 0.f);
      kept_when(&rays.objects, false);
      size_t kept_sprites = 0;
      for (const uint32_t sprite : {0x40B1E645u, 0x61E4A91Du}) {
        game_list.Bind(sprite);
        kept_sprites += skips() ? 0u : 1u;
      }
      std::printf("Rays Replace Shadow Maps: a draw into the map skipped %d, kept under each of 7 conditions %zu, the forests' sprites kept %zu of 2\n",
                  skipped_draw ? 1 : 0, kept_draws, kept_sprites);
      CHECK(skipped_draw && kept_draws == 7 && kept_sprites == 2);
      rays.replace_maps = 0.f;
      rays.objects = false;
      rays.shadow_map_target = 0;
      rays.shadow_map_viewport = {};
      rays.visibility_frame = UINT32_MAX;
    }
    rays.ground = false;
    rays.proxy_queue = nullptr;
    state.ready = false;
    replay.enabled = false;
    replay.rays = false;
    replay.recording = true;
    twattila::rt_scene::Update({});
  }

  // 9. Guides.
  if (!anti_aliasing_alone) {
    auto& rays = ruse::ray_tracing::state;
    REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_A8R8G8B8, &rays.guide_albedo));
    REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_A16B16G16R16F, &rays.guide_normal));
    REQUIRE(bridge::MakeShared(devices.proxy.Get(), host, D3DFMT_A16B16G16R16F, &rays.guide_water));
    const ComPtr<IDirect3DTexture9> scene = MakeTarget(host, D3DFMT_A2R10G10B10);
    REQUIRE(scene != nullptr);
    const ComPtr<IDirect3DSurface9> scene_surface = Level(scene.Get());
    // Something in them first, then the clear the trace point makes.
    for (IDirect3DSurface9* guide : {rays.guide_albedo.host_surface.Get(), rays.guide_normal.host_surface.Get(), rays.guide_water.host_surface.Get()}) {
      CHECK(SUCCEEDED(host->ColorFill(guide, nullptr, D3DCOLOR_ARGB(255, 255, 255, 255))));
      CHECK(SUCCEEDED(host->ColorFill(guide, nullptr, D3DCOLOR_ARGB(0, 0, 0, 0))));
    }
    const ComPtr<ID3DBlob> guide_code = Compile(GUIDE_PS, "ps_3_0");
    ComPtr<IDirect3DPixelShader9> guide_ps;
    REQUIRE(SUCCEEDED(host->CreatePixelShader(static_cast<const DWORD*>(guide_code->GetBufferPointer()), guide_ps.GetAddressOf())));
    const auto draw = [&](const std::array<float, 16>& outputs, std::array<DWORD, 3> masks, bool blend) {
      host->SetRenderTarget(0, scene_surface.Get());
      ruse::ray_tracing::BindGuides(host, true);
      host->SetDepthStencilSurface(nullptr);
      const D3DVIEWPORT9 viewport = {.X = 0, .Y = 0, .Width = WIDTH, .Height = HEIGHT, .MinZ = 0.f, .MaxZ = 1.f};
      host->SetViewport(&viewport);
      for (const auto [render_state, value] : std::initializer_list<std::pair<D3DRENDERSTATETYPE, DWORD>>{
               {D3DRS_ZENABLE, FALSE}, {D3DRS_ZWRITEENABLE, FALSE}, {D3DRS_ALPHATESTENABLE, FALSE}, {D3DRS_CULLMODE, D3DCULL_NONE},
               {D3DRS_STENCILENABLE, FALSE}, {D3DRS_SRGBWRITEENABLE, FALSE}, {D3DRS_ALPHABLENDENABLE, blend ? TRUE : FALSE},
               {D3DRS_SEPARATEALPHABLENDENABLE, FALSE}, {D3DRS_BLENDOP, D3DBLENDOP_ADD}, {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA},
               {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA}, {D3DRS_COLORWRITEENABLE, 0xF}, {D3DRS_COLORWRITEENABLE1, masks[0]},
               {D3DRS_COLORWRITEENABLE2, masks[1]}, {D3DRS_COLORWRITEENABLE3, masks[2]}}) {
        host->SetRenderState(render_state, value);
      }
      const std::array<float, 4> half_pixel = {-1.f / WIDTH, 1.f / HEIGHT, 0.f, 0.f};
      host->SetVertexShader(state.quad.Get());
      host->SetVertexShaderConstantF(0, half_pixel.data(), 1);
      host->SetPixelShader(guide_ps.Get());
      host->SetPixelShaderConstantF(0, outputs.data(), 4);
      host->SetVertexDeclaration(state.quad_layout.Get());
      constexpr std::array<float, 8> STRIP = {-1.f, 1.f, 1.f, 1.f, -1.f, -1.f, 1.f, -1.f};
      CHECK(SUCCEEDED(host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, STRIP.data(), 2 * sizeof(float))));
    };
    // An opaque terrain draw (oC1 / oC2 written, oC3 masked), then a blended water draw (oC1 masked, oC2 / oC3 written).
    draw({0.5f, 0.5f, 0.5f, 1.f, 0.25f, 0.5f, 0.75f, 1.f, 0.f, 0.f, 1.f, 1.f, 3.f, 4.f, 5.f, 1.f}, {0xF, 0xF, 0}, false);
    draw({1.f, 1.f, 1.f, 0.25f, 1.f, 1.f, 1.f, 0.25f, 1.f, 0.f, 0.f, 0.25f, 8.f, 8.f, 8.f, 1.f}, {0, 0xF, 0xF}, true);
    ruse::ray_tracing::BindGuides(host, false);
    std::array<ComPtr<IDirect3DSurface9>, 3> bound;
    for (DWORD index = 0; index < bound.size(); ++index) host->GetRenderTarget(index + 1, bound[index].GetAddressOf());
    CHECK(bound[0] == nullptr && bound[1] == nullptr && bound[2] == nullptr);
    bridge::WaitHost(host);
    const std::vector<uint8_t> albedo = ReadProxy(devices, rays.guide_albedo.proxy.Get(), 4);
    const std::vector<uint8_t> normal = ReadProxy(devices, rays.guide_normal.proxy.Get(), 8);
    const std::vector<uint8_t> water = ReadProxy(devices, rays.guide_water.proxy.Get(), 8);
    size_t right = 0;
    for (size_t pixel = 0; pixel < static_cast<size_t>(WIDTH) * HEIGHT; ++pixel) {
      const uint8_t* bgra = albedo.data() + (pixel * 4);
      const bool albedo_kept = std::abs(bgra[2] - 64) <= 1 && std::abs(bgra[1] - 128) <= 1 && std::abs(bgra[0] - 191) <= 1 && bgra[3] == 255;
      const bool normal_lerped = std::abs(Half(normal, pixel * 4) - 0.25f) < 0.01f && std::abs(Half(normal, (pixel * 4) + 1)) < 0.01f
                                 && std::abs(Half(normal, (pixel * 4) + 2) - 0.75f) < 0.01f;
      const float water_w = Half(water, (pixel * 4) + 3);
      const bool water_whole = water_w > 0.f && std::abs((Half(water, pixel * 4) / water_w) - 8.f) < 0.05f;
      if (albedo_kept && normal_lerped && water_whole) ++right;
    }
    std::printf("Guides: %zu of %zu pixels right (albedo kept by its mask, normal lerped by the alpha, water rgb / w 8); water w %.3f "
                "(1: each target's own alpha, 0.25: oC0's)\n",
                right, static_cast<size_t>(WIDTH) * HEIGHT, Half(water, 3));
    CHECK(right == static_cast<size_t>(WIDTH) * HEIGHT);
    rays.guide_albedo = {};
    rays.guide_normal = {};
    rays.guide_water = {};
  }

  // 13. Time Each Pass (bridge.hpp): a requested frame's stamps at its present, the camera pass, the bloom, the final
  // post and its present (no trace point, no anti-aliasing: not reached), the answer a few presents on.
  if (!anti_aliasing_alone) {
    state = bridge::State{};
    state.pass_timing.requested = true;
    bridge::OnPresent(host);
    const uint32_t stamped = state.pass_timing.frame;
    const auto stamp_after = [&](bridge::PassBound bound) {
      host->SetRenderTarget(0, scratch_surface.Get());
      host->SetDepthStencilSurface(depth_surface.Get());
      REQUIRE(SUCCEEDED(host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.f, 0)));
      DrawGround(host, ground_draw, flat_ps.Get(), ground, &VIEW_PROJECTION, VIEW_PROJECTION);
      host->SetDepthStencilSurface(nullptr);
      bridge::StampPass(host, bound);
    };
    stamp_after(bridge::CAMERA_PASS);
    stamp_after(bridge::BLOOM);
    bridge::OnFinalPost(&command_list, true, state.frame);
    int presents = 0;
    while (!state.pass_timing.answered && presents < 200) {
      bridge::WaitHost(host);  // the frame's work submitted, as a present would
      bridge::OnPresent(host);
      ++presents;
    }
    const std::array<double, bridge::PASS_BOUNDS>& ms = state.pass_timing.ms;
    std::printf("Time Each Pass: frame %u answered %d after %d presents; camera pass %.3f, trace point %.0f, bloom %.3f, final post %.3f, present %.3f ms\n",
                stamped, state.pass_timing.answered ? 1 : 0, presents, ms[bridge::CAMERA_PASS], ms[bridge::TRACE_START], ms[bridge::BLOOM],
                ms[bridge::FINAL_POST], ms[bridge::FRAME_END]);
    CHECK(stamped != UINT32_MAX && state.pass_timing.answered && ms[bridge::FRAME_START] == 0.0);
    CHECK(ms[bridge::CAMERA_PASS] >= 0.0 && ms[bridge::BLOOM] >= ms[bridge::CAMERA_PASS] && ms[bridge::FINAL_POST] >= ms[bridge::BLOOM]);
    CHECK(ms[bridge::FRAME_END] >= ms[bridge::FINAL_POST] && ms[bridge::TRACE_START] == -1.0 && ms[bridge::ANTI_ALIASED] == -1.0);
    // Nothing stamped after it.
    CHECK(state.pass_timing.frame == UINT32_MAX);
  }

  // 7. H2: the helper's anti-aliasing on an aliased frame drawn with each frame's jitter.
  if (!twattila::dlaa_bridge::HelperInstalled()) {
    std::printf("H2: no renodx-tw-dlaa64.exe beside the test: skipped\n");
  } else {
    // A fresh bridge as the addon starts it (Ready makes the shaders, textures and the helper's set on the first Evaluate).
    state = bridge::State{};
    state.width = WIDTH;
    state.height = HEIGHT;
    state.display_width = DISPLAY_WIDTH;
    state.display_height = DISPLAY_HEIGHT;
    state.enabled = true;
    state.upscaler = (upscaler == "fsr") ? twattila::dlaa_bridge::UPSCALER_FSR
                                         : ((upscaler == "xess") ? twattila::dlaa_bridge::UPSCALER_XESS : twattila::dlaa_bridge::UPSCALER_DLSS);
    switch (preset) {
      case 'K': state.dlss_preset = twattila::upscaler_feed::PRESET_K; break;
      case 'M': state.dlss_preset = twattila::upscaler_feed::PRESET_M; break;
      case 'N': state.dlss_preset = twattila::upscaler_feed::PRESET_DEFAULT; break;
      default:  break;
    }
    std::printf("H2 %s: preset %u\n", upscaler.c_str(), state.dlss_preset);
    const ComPtr<IDirect3DTexture9> scene = MakeTarget(host, D3DFMT_A2R10G10B10);
    REQUIRE(scene != nullptr);
    const ComPtr<IDirect3DSurface9> scene_surface = Level(scene.Get());
    std::ranges::copy(VIEW_PROJECTION, state.camera.begin());
    std::ranges::copy(inverse_float, state.camera.begin() + 16);
    state.camera[32] = RENDER_DT;
    state.camera_valid = true;
    state.pixel_texture_0 = reinterpret_cast<uint64_t>(scene.Get());
    state.depth_stencil = reinterpret_cast<uint64_t>(depth_surface.Get());
    register_depth();
    constexpr float BACKGROUND = 0.2f;
    constexpr float FOREGROUND = 0.8f;
    const auto draw_frame = [&](bool jittered) {
      host->SetRenderTarget(0, scene_surface.Get());
      host->SetDepthStencilSurface(depth_surface.Get());
      host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, D3DCOLOR_COLORVALUE(BACKGROUND, BACKGROUND, BACKGROUND, 1.f), 1.f, 0);
      host->SetRenderState(D3DRS_ZENABLE, TRUE);
      host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
      host->SetVertexShaderConstantF(0, VIEW_PROJECTION.data(), 4);
      std::ranges::copy(VIEW_PROJECTION, state.vertex_constants.begin());
      state.viewport_is_frame_sized = jittered;
      bridge::OnDraw(&command_list, 0);
      const std::array<float, 4> foreground = {FOREGROUND, FOREGROUND, FOREGROUND, 1.f};
      host->SetPixelShaderConstantF(0, foreground.data(), 1);
      DrawGround(host, ground_draw, flat_ps.Get(), ground, nullptr, VIEW_PROJECTION);
      host->SetDepthStencilSurface(nullptr);
    };
    draw_frame(false);
    const std::vector<uint8_t> aliased = ReadHost(host, scene_surface.Get(), 4);
    // The helper starts in the background (its D3D12 device, the upscaler): frames until its first result (at most 20 s),
    // then every frame must have one.
    const ULONGLONG started = GetTickCount64();
    int waited = 0;
    int evaluated = 0;
    int missed = 0;
    while (evaluated + missed < 24 && GetTickCount64() - started < 20000) {
      bridge::OnPresent(host);
      draw_frame(true);
      host->BeginScene();
      bridge::Evaluate(&command_list, __bridge_quad, __bridge_prepare, __bridge_writeback);
      host->EndScene();
      if (!state.reset) {
        ++evaluated;
      } else if (evaluated > 0) {
        ++missed;
      } else {
        ++waited;
        Sleep(10);
      }
    }
    std::printf("H2 %s: first result after %d frames (%llu ms), then %d evaluated, %d missed; ready %d, failed %d, %s\n", upscaler.c_str(), waited,
                GetTickCount64() - started, evaluated, missed, state.ready ? 1 : 0, state.failed ? 1 : 0, twattila::dlaa_bridge::bridge.status.c_str());
    CHECK(evaluated == 24 && missed == 0);
    const std::vector<uint8_t> result = ReadHost(host, scene_surface.Get(), 4);
    // 7b. The history starts again (the request's reset) on the first frame of a camera cut (the eye 40 m on, or turned by 60
    // degrees) and after a frame without an evaluation, and on no other; the zoom of FSR and XeSS is this frame's.
    {
      auto& helper = twattila::dlaa_bridge::bridge;
      Matrix last = view_projection;
      const auto frame_resets = [&](const Matrix& current) {
        std::ranges::copy(ToFloat(last), state.camera.begin());
        std::ranges::copy(ToFloat(Inverse(current)), state.camera.begin() + 16);
        last = current;
        bridge::OnPresent(host);
        draw_frame(true);
        host->BeginScene();
        bridge::Evaluate(&command_list, __bridge_quad, __bridge_prepare, __bridge_writeback);
        host->EndScene();
        return helper.shared->reset != 0;
      };
      // The camera moved along x, turned about the vertical through its eye, or zoomed (rows 0 and 1).
      const auto moved = [&](double x) { return Multiply(view_projection, {1, 0, 0, -x, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}); };
      const auto turned = [&](double degrees) {
        const double c = std::cos(degrees * 3.14159265358979 / 180);
        const double s = std::sin(degrees * 3.14159265358979 / 180);
        std::array<double, 3> eye = {};
        std::array<double, 16> ignored = {};
        std::ranges::copy(inverse_float, state.camera.begin() + 16);
        REQUIRE(bridge::CurrentCamera(&ignored, &eye));
        const Matrix about = {c, -s, 0, eye[0] - (c * eye[0]) + (s * eye[1]), s, c, 0, eye[1] - (s * eye[0]) - (c * eye[1]), 0, 0, 1, 0, 0, 0, 0, 1};
        return Multiply(view_projection, about);
      };
      const auto zoomed = [&](double factor) {
        Matrix result = view_projection;
        for (int column = 0; column < 8; ++column) result[column] *= factor;
        return result;
      };
      const bool still = frame_resets(view_projection);
      const bool step = frame_resets(moved(100));  // 1 m
      const bool jump = frame_resets(moved(4100));  // 40 m on
      const bool after_jump = frame_resets(moved(4100));
      const bool turn = frame_resets(turned(60));
      const bool after_turn = frame_resets(turned(60));
      const bool zoom = frame_resets(zoomed(1.5));
      const float zoom_sent = helper.shared->view_to_clip[5];
      bridge::OnPresent(host);  // a frame without an evaluation
      const bool gap = frame_resets(zoomed(1.5));
      const bool after_gap = frame_resets(zoomed(1.5));
      const double p11 = std::sqrt((view_projection[4] * view_projection[4]) + (view_projection[5] * view_projection[5])
                                   + (view_projection[6] * view_projection[6]));
      std::printf("H2 %s: resets still %d step %d jump %d then %d turn %d then %d zoom %d gap %d then %d; the zoom sent %.4f of %.4f\n",
                  upscaler.c_str(), still, step, jump, after_jump, turn, after_turn, zoom, gap, after_gap, zoom_sent, 1.5 * p11);
      CHECK(!still && !step && jump && !after_jump && turn && !after_turn && !zoom && gap && !after_gap);
      CHECK(std::abs(zoom_sent - (1.5 * p11)) < 1e-4);
      std::ranges::copy(VIEW_PROJECTION, state.camera.begin());
      std::ranges::copy(inverse_float, state.camera.begin() + 16);
    }
    const auto red = [](const std::vector<uint8_t>& pixels, int x, int y) {
      uint32_t pixel = 0;
      std::memcpy(&pixel, pixels.data() + ((static_cast<size_t>(y) * WIDTH + x) * 4), 4);
      return static_cast<int>(Codes(pixel, D3DFMT_A2R10G10B10)[0]);
    };
    const int background = static_cast<int>(std::lround(BACKGROUND * 1023));
    const int foreground = static_cast<int>(std::lround(FOREGROUND * 1023));
    size_t flat = 0;
    size_t flat_kept = 0;
    // Per tone (0 the background, 1 the foreground): flat pixels, those kept and the result's codes' sum, printed: a
    // failure's cause (one tone's brightness changed, or the picture moved).
    std::array<size_t, 2> tone_flat = {};
    std::array<size_t, 2> tone_kept = {};
    std::array<int64_t, 2> tone_sum = {};
    size_t edge = 0;
    size_t edge_between = 0;
    for (int y = 3; y < static_cast<int>(HEIGHT) - 3; ++y) {
      for (int x = 3; x < static_cast<int>(WIDTH) - 3; ++x) {
        int lowest = 1023;
        int highest = 0;
        for (int dy = -3; dy <= 3; ++dy) {
          for (int dx = -3; dx <= 3; ++dx) {
            lowest = std::min(lowest, red(aliased, x + dx, y + dy));
            highest = std::max(highest, red(aliased, x + dx, y + dy));
          }
        }
        const int got = red(result, x, y);
        const int drawn = red(aliased, x, y);
        if (lowest == highest) {
          const bool kept = std::abs(got - drawn) <= 3;
          const size_t tone = (drawn > (background + foreground) / 2) ? 1 : 0;
          ++flat;
          ++tone_flat[tone];
          tone_sum[tone] += got;
          if (kept) {
            ++flat_kept;
            ++tone_kept[tone];
          }
        } else if (std::abs(red(aliased, x + 1, y) - drawn) > 100 || std::abs(red(aliased, x, y + 1) - drawn) > 100) {
          ++edge;
          if (got > background + 8 && got < foreground - 8) ++edge_between;
        }
      }
    }
    std::printf("H2 %s: flat %zu (kept %zu), edge %zu (between the colours %zu)\n", upscaler.c_str(), flat, flat_kept, edge, edge_between);
    for (size_t tone = 0; tone < 2; ++tone) {
      std::printf("H2 %s: flat %s (code %d) %zu (kept %zu), the result's mean code %.1f\n", upscaler.c_str(), (tone == 0 ? "background" : "foreground"),
                  (tone == 0 ? background : foreground), tone_flat[tone], tone_kept[tone],
                  (tone_flat[tone] != 0) ? static_cast<double>(tone_sum[tone]) / static_cast<double>(tone_flat[tone]) : 0.0);
    }
    CHECK(flat > 1000 * SCENE_AREA && flat_kept >= flat * 99 / 100);
    // Edge pixels lie along the quad's outline: x SCENE_SCALE.
    CHECK(edge > 50 * SCENE_SCALE && edge_between * 2 >= edge);

    // 8. Frame generation through R.U.S.E.'s hand-over (frame_generation.hpp's Install and present event need ReShade:
    // their state set here, the present's request made as OnReshadePresent makes it).
    if (upscaler == "dlss" && !anti_aliasing_alone) {
      namespace generation = twattila::frame_generation;
      auto& generation_state = generation::internal::state;
      auto& helper = twattila::dlaa_bridge::bridge;
      const ShaderInjectData injection = {.peak_white_nits = 1000.f, .diffuse_white_nits = 203.f, .graphics_white_nits = 203.f, .swap_chain_encoding = 0.f};
      generation_state.vertex_code = __swap_chain_proxy_vertex_shader_dx11;
      generation_state.pixel_code = __swap_chain_proxy_pixel_shader_dx11;
      generation_state.hdr10_pixel_code = __fg_hdr10;
      generation_state.injection = &injection;
      generation_state.injection_bytes = sizeof(injection);
      generation_state.format = DXGI_FORMAT_R10G10B10A2_UNORM;  // the proxy's HDR10 back buffer, as its first present sets it
      generation::Update({.multiplier = 2});
      RECT frame_rect = {0, 0, static_cast<LONG>(DISPLAY_WIDTH), static_cast<LONG>(DISPLAY_HEIGHT)};
      AdjustWindowRect(&frame_rect, WS_OVERLAPPEDWINDOW, FALSE);
      // Topmost while it runs, and asked to the front: DLSS-G generates only for the window in front (header, 8). The
      // frame-sized client area over the screen's origin (its frame off the screen's edges).
      SetWindowPos(devices.window, HWND_TOPMOST, frame_rect.left, frame_rect.top, frame_rect.right - frame_rect.left, frame_rect.bottom - frame_rect.top,
                   SWP_NOACTIVATE);
      ShowWindow(devices.window, SW_SHOW);
      SetForegroundWindow(devices.window);
      const ComPtr<IDirect3DTexture9> post = MakeTarget(host, D3DFMT_A16B16G16R16F, D3DUSAGE_RENDERTARGET, DISPLAY_WIDTH, DISPLAY_HEIGHT);
      REQUIRE(post != nullptr);
      const ComPtr<IDirect3DSurface9> post_surface = Level(post.Get());
      const D3D11_TEXTURE2D_DESC back_desc = {.Width = DISPLAY_WIDTH, .Height = DISPLAY_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R10G10B10A2_UNORM,
                                              .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
      ComPtr<ID3D11Texture2D> back;
      ComPtr<ID3D11RenderTargetView> back_view;
      REQUIRE(SUCCEEDED(devices.proxy->CreateTexture2D(&back_desc, nullptr, back.GetAddressOf()))
              && SUCCEEDED(devices.proxy->CreateRenderTargetView(back.Get(), nullptr, back_view.GetAddressOf())));
      auto* context = devices.context.Get();
      uint32_t frame_index = 0;
      int ready_frames = 0;
      int requests = 0;
      int presented = 0;
      int refused = 0;  // after the first presented
      int front_frames = 0;  // presents in a row with this process's window in front
      for (int frame = 0; frame < 300; ++frame) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        draw_frame(true);
        host->BeginScene();
        bridge::Evaluate(&command_list, __bridge_quad, __bridge_prepare, __bridge_writeback);
        host->EndScene();
        // The final post into the back buffer's FP16 clone (grey, gamma 2.2), then the UI's first draw, then the present.
        host->SetRenderTarget(0, post_surface.Get());
        host->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_COLORVALUE(0.5f, 0.5f, 0.5f, 1.f), 1.f, 0);
        // In the game both run inside its scene (the UI draw's event): StretchRect there.
        host->BeginScene();
        bridge::OnFinalPost(&command_list, true, state.frame);
        bridge::KeepHudless(host);
        host->EndScene();
        bridge::OnPresent(host);
        host->PresentEx(nullptr, nullptr, nullptr, nullptr, 0);
        if (state.generation_ready) ++ready_frames;
        // The proxy's present: KeepFrame, then frame_generation's present event with the proxy's back buffer.
        bridge::KeepFrame(context);
        const std::array<float, 4> back_colour = {0.25f, 0.3f, 0.35f, 1.f};
        context->ClearRenderTargetView(back_view.Get(), back_colour.data());
        const bool kept = std::exchange(generation_state.kept, false);
        if (!helper.fg_frame || helper.fg_format != generation_state.format || helper.width != DISPLAY_WIDTH || helper.height != DISPLAY_HEIGHT) continue;
        twattila::dlaa_bridge::BeforeSharedWrites(context);
        context->CopyResource(helper.fg_frame.Get(), back.Get());
        const generation::Inputs& inputs = generation_state.inputs;
        twattila::dlaa_bridge::FrameRequest request = {.window = devices.window, .multiplier = 2, .hud_recomposition = true,
                                                       .hudless = kept && std::exchange(generation_state.hudless, false), .inputs = kept,
                                                       .frame_index = ++frame_index};
        if (kept) {
          request.width = inputs.width;
          request.height = inputs.height;
          request.jitter_x = inputs.jitter_x;
          request.jitter_y = inputs.jitter_y;
          request.reset = inputs.reset;
          request.view_to_clip = inputs.view_to_clip;
          request.view_projection = inputs.view_projection;
          request.previous_view_projection = inputs.previous_view_projection;
          request.camera = inputs.camera;
          request.near_plane = inputs.near_plane;
          request.far_plane = inputs.far_plane;
        }
        ++requests;
        if (twattila::dlaa_bridge::PresentFrame(context, request)) {
          ++presented;
        } else if (presented > 0) {
          ++refused;
        }
        DWORD front_process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &front_process);
        front_frames = (front_process == GetCurrentProcessId()) ? (front_frames + 1) : 0;
        if (frame % 60 == 59) {
          std::printf("FG frame %d: %u shown a rendered frame%s; %s\n", frame + 1, twattila::dlaa_bridge::FrameGenerationPresented() & 0xFFu,
                      (front_frames > 0) ? "" : " (this window not in front: DLSS-G off)", twattila::dlaa_bridge::FrameGenerationStatus().c_str());
        }
        Sleep(16);
      }
      // The HUD-less image the helper got: the post's grey (128 / 255) through the swap chain shader's HDR10 (gamma 2.2,
      // 203 nits, PQ).
      const double light = std::pow(128.0 / 255.0, 2.2) * 203.0 / 10000.0;
      const double m1 = 0.1593017578125;
      const double m2 = 78.84375;
      const double powered = std::pow(light, m1);
      const double expected_code = std::pow((0.8359375 + (18.8515625 * powered)) / (1.0 + (18.6875 * powered)), m2) * 1023.0;
      // No HUD-less texture shared (the helper never took frame generation): its worst code infinite, the bar fails.
      std::printf("FG: the helper's HUD-less texture shared %d (%d requests, %d presented)\n",
                  (helper.fg_hudless != nullptr) ? 1 : 0, requests, presented);
      CHECK(helper.fg_hudless != nullptr);
      const std::vector<uint8_t> hudless =
          (helper.fg_hudless != nullptr) ? ReadProxy(devices, helper.fg_hudless.Get(), 4) : std::vector<uint8_t>{};
      double worst_code = hudless.empty() ? INFINITY : 0;
      for (size_t index = 0; index < hudless.size() / 4; ++index) {
        uint32_t pixel = 0;
        std::memcpy(&pixel, hudless.data() + (index * 4), 4);
        for (const uint32_t code : {pixel & 1023u, (pixel >> 10) & 1023u, (pixel >> 20) & 1023u}) {
          worst_code = std::max(worst_code, std::abs(static_cast<double>(code) - expected_code));
        }
      }
      const generation::Inputs& inputs = generation_state.inputs;
      std::printf("FG: %d frames ready, %d requests, %d presented, %d refused after, failed %d, %u shown a rendered frame; HUD-less worst %.1f codes from %.1f; near %.1f, "
                  "far %.4g, eye (%.0f, %.0f, %.0f), forward (%.3f, %.3f, %.3f); %s\n",
                  ready_frames, requests, presented, refused, twattila::dlaa_bridge::FrameGenerationFailed() ? 1 : 0,
                  twattila::dlaa_bridge::FrameGenerationPresented() & 0xFFu, worst_code, expected_code, inputs.near_plane, inputs.far_plane, inputs.camera[0],
                  inputs.camera[1], inputs.camera[2], inputs.camera[9], inputs.camera[10], inputs.camera[11],
                  twattila::dlaa_bridge::FrameGenerationStatus().c_str());
      const Vector eye = Unproject(inverse, 0, 0, 0);
      const Vector far_eye = Unproject(inverse, 0, 0, 1);
      std::array<double, 3> forward = {far_eye[0] - eye[0], far_eye[1] - eye[1], far_eye[2] - eye[2]};
      const double forward_length = std::sqrt((forward[0] * forward[0]) + (forward[1] * forward[1]) + (forward[2] * forward[2]));
      double forward_error = 0;
      for (int axis = 0; axis < 3; ++axis) forward_error = std::max(forward_error, std::abs((forward[axis] / forward_length) - inputs.camera[9 + axis]));
      CHECK(ready_frames >= 298);
      CHECK(requests >= 298 && presented >= 280 && refused == 0);
      CHECK(!twattila::dlaa_bridge::FrameGenerationFailed());
      if (front_frames >= 60) {
        CHECK((twattila::dlaa_bridge::FrameGenerationPresented() & 0xFFu) == 2u);
      } else {
        std::printf("FG: 2 a rendered frame not judged: this window wasn't in front\n");
      }
      CHECK(worst_code <= 2.0);
      // In metres, as the rays' camera (bridge.hpp HELPER_METRES).
      CHECK(std::abs(inputs.near_plane - 50.0) < 0.05 && std::abs(inputs.far_plane / 5e5 - 1.0) < 0.05);
      CHECK(forward_error < 1e-3);
      generation::Update({});
      SetWindowPos(devices.window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
      ShowWindow(devices.window, SW_HIDE);
    }

    // 12. The rays end to end at the trace camera's world (near 2e6 world units).
    {
      auto& rays = ruse::ray_tracing::state;
      auto& replay = ruse::replay::state;
      struct GameDevice : mock::Device {
        std::unordered_map<uint64_t, uint64_t> sizes;
        reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d9; }
        reshade::api::resource_desc get_resource_desc(reshade::api::resource resource) const override {
          return {sizes.at(resource.handle), reshade::api::memory_heap::cpu_to_gpu, reshade::api::resource_usage::vertex_buffer};
        }
      } game_device;
      mock::CommandList proxy_list;
      proxy_list.owner = &proxy_device;
      proxy_list.native = devices.context;
      struct ProxyQueue : reshade::api::command_queue {
        reshade::api::command_list* list = nullptr;
        uint64_t get_native() const override { return 0; }
        void get_private_data(const uint8_t[16], uint64_t*) const override {}
        void set_private_data(const uint8_t[16], const uint64_t) override {}
        reshade::api::device* get_device() override { return nullptr; }
        reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
        void wait_idle() const override {}
        void flush_immediate_command_list() const override {}
        reshade::api::command_list* get_immediate_command_list() override { return list; }
        void begin_debug_event(const char*, const float[4]) override {}
        void end_debug_event() override {}
        void insert_debug_marker(const char*, const float[4]) override {}
        bool wait(reshade::api::fence, uint64_t) override { return false; }
        bool signal(reshade::api::fence, uint64_t) override { return false; }
        uint64_t get_timestamp_frequency() const override { return 0; }
      } proxy_queue;
      proxy_queue.list = &proxy_list;

      // The ground VS's draw as the replay records it: its declaration (SHORT4 position), its four corners and six indices
      // mirrored from the game's writes, c0-c12 as DrawGround sets them.
      constexpr uint64_t DECLARATION = 0xDEC1;
      constexpr uint64_t CORNERS = 0xB0F1;
      constexpr uint64_t INDICES = 0xB0F2;
      reshade::api::input_element position = {.semantic = "POSITION", .semantic_index = 0, .format = reshade::api::format::r16g16b16a16_sint};
      const reshade::api::pipeline_subobject declaration = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = 1, .data = &position};
      ruse::replay::OnInitPipeline(&game_device, {}, 1, &declaration, {DECLARATION});
      const auto mirror = [&](uint64_t handle, std::vector<uint8_t> bytes) {
        game_device.sizes[handle] = bytes.size();
        void* pointer = bytes.data();
        ruse::replay::OnMapBuffer(&game_device, {handle}, 0, UINT64_MAX, reshade::api::map_access::write_only, &pointer);
        ruse::replay::OnUnmapBuffer(&game_device, {handle});
      };
      constexpr uint64_t WALL_CORNERS = 0xB0F6;  // 12d's wall
      constexpr std::array<uint16_t, 6> QUAD_INDICES = {0, 1, 2, 2, 1, 3};
      for (const auto& [buffer, quad] : {std::pair{CORNERS, GROUND_QUAD}, std::pair{WALL_CORNERS, WALL_QUAD}}) {
        const auto* quad_bytes = reinterpret_cast<const uint8_t*>(quad.data());
        mirror(buffer, {quad_bytes, quad_bytes + sizeof(quad)});
      }
      mirror(INDICES, {reinterpret_cast<const uint8_t*>(QUAD_INDICES.data()), reinterpret_cast<const uint8_t*>(QUAD_INDICES.data()) + sizeof(QUAD_INDICES)});
      // 12b's tiles: a 17 x 17 grid over the box (512 triangles).
      constexpr uint64_t GRID = 0xB0F3;
      constexpr uint64_t GRID_INDICES = 0xB0F4;
      constexpr int GRID_SIDE = 17;
      constexpr uint32_t GRID_INDEX_COUNT = (GRID_SIDE - 1) * (GRID_SIDE - 1) * 6;
      {
        std::vector<int16_t> corners;
        std::vector<uint16_t> grid_indices;
        for (int y = 0; y < GRID_SIDE; ++y) {
          for (int x = 0; x < GRID_SIDE; ++x) {
            corners.insert(corners.end(), {static_cast<int16_t>(x * 32767 / (GRID_SIDE - 1)), static_cast<int16_t>(y * 32767 / (GRID_SIDE - 1)), 0, 1});
          }
        }
        for (int y = 0; y + 1 < GRID_SIDE; ++y) {
          for (int x = 0; x + 1 < GRID_SIDE; ++x) {
            const auto corner = static_cast<uint16_t>((y * GRID_SIDE) + x);
            grid_indices.insert(grid_indices.end(), {corner, static_cast<uint16_t>(corner + 1), static_cast<uint16_t>(corner + GRID_SIDE),
                                                     static_cast<uint16_t>(corner + GRID_SIDE), static_cast<uint16_t>(corner + 1),
                                                     static_cast<uint16_t>(corner + GRID_SIDE + 1)});
          }
        }
        const auto* corner_bytes = reinterpret_cast<const uint8_t*>(corners.data());
        const auto* index_bytes = reinterpret_cast<const uint8_t*>(grid_indices.data());
        mirror(GRID, {corner_bytes, corner_bytes + (corners.size() * sizeof(int16_t))});
        mirror(GRID_INDICES, {index_bytes, index_bytes + (grid_indices.size() * sizeof(uint16_t))});
      }
      const auto ground_shader = std::ranges::lower_bound(ruse::replay::SHADERS, ruse::replay::GROUND_SHADER, {}, &ruse::replay::ReplayShader::hash);
      REQUIRE(ground_shader != ruse::replay::SHADERS.end() && ground_shader->hash == ruse::replay::GROUND_SHADER);
      const auto record = [&](const Ground& box, uint64_t vertices = CORNERS, uint64_t indices = INDICES, uint32_t index_count = 6) {
        std::array<float, 13 * 4> constants = {};
        std::ranges::copy(VIEW_PROJECTION, constants.begin());
        constants[(7 * 4) + 3] = 1.f;  // SUN_VIEW's last element (DrawGround's c4-c7)
        std::copy_n(VIEW_PROJECTION.begin(), 4, constants.begin() + (8 * 4));
        std::copy_n(VIEW_PROJECTION.begin() + 4, 4, constants.begin() + (9 * 4));
        std::copy_n(VIEW_PROJECTION.begin() + 12, 4, constants.begin() + (10 * 4));
        std::ranges::copy(box.box_min, constants.begin() + (11 * 4));
        std::ranges::copy(box.box_max, constants.begin() + (12 * 4));
        const size_t at = replay.constants.size();
        replay.constants.insert(replay.constants.end(), constants.begin(), constants.begin() + (ground_shader->registers * 4));
        ++replay.counts.recorded;
        replay.draws.push_back({.shader = &*ground_shader, .declaration = DECLARATION, .streams = {vertices}, .offsets = {}, .strides = {8},
                                .index_buffer = indices, .index_offset = 0, .index_size = 2, .index_count = index_count, .first_index = 0,
                                .vertex_offset = 0, .topology = static_cast<uint32_t>(reshade::api::primitive_topology::triangle_list),
                                .constants = at});
      };
      const float quarter_x = 0.25f * (ground.box_max[0] - ground.box_min[0]);
      const float quarter_y = 0.25f * (ground.box_max[1] - ground.box_min[1]);
      const Ground plateau = {
          .box_min = {ground.box_min[0] + quarter_x, ground.box_min[1] + quarter_y, ground.box_min[2] + 1000.f, 1.f},
          .box_max = {ground.box_max[0] - quarter_x, ground.box_max[1] - quarter_y, ground.box_max[2] + 1000.f, 1.f},
          .height = ground.height + 1000.0,
      };
      // A low sun over +x: the plateau's shadow falls 2,000 units (its height / tan 26.6 degrees) toward -x.
      const std::array<double, 3> toward_sun = {0.894427, 0.0, 0.447214};
      // The CPU's answer per pixel: 1 lit, 0 shadowed, -1 neither (off the ground, on the plateau, or near a shadow edge).
      std::vector<int> expected(static_cast<size_t>(WIDTH) * HEIGHT, -1);
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const GroundHit hit = HitGround(inverse, ground, x, y);
          if (hit.inside < 0.02 || HitGround(inverse, plateau, x, y).inside > -0.02) continue;
          const double rise = 1000.0 / toward_sun[2];
          const double sun_x = hit.point[0] + (rise * toward_sun[0]);
          const double sun_y = hit.point[1] + (rise * toward_sun[1]);
          const double margin = 0.02 * (plateau.box_max[0] - plateau.box_min[0]);
          const bool inside = sun_x > plateau.box_min[0] + margin && sun_x < plateau.box_max[0] - margin && sun_y > plateau.box_min[1] + margin
                              && sun_y < plateau.box_max[1] - margin;
          const bool outside = sun_x < plateau.box_min[0] - margin || sun_x > plateau.box_max[0] + margin || sun_y < plateau.box_min[1] - margin
                               || sun_y > plateau.box_max[1] + margin;
          if (inside || outside) expected[(static_cast<size_t>(y) * WIDTH) + x] = inside ? 0 : 1;
        }
      }
      const ComPtr<IDirect3DTexture9> mask = MakeTarget(host, D3DFMT_A8R8G8B8);
      REQUIRE(mask != nullptr);
      const ComPtr<IDirect3DSurface9> mask_surface = Level(mask.Get());
      // The game's Render size reduction changed and changed back (its menu, in a battle), before the rays start.
      ChangeRenderSize(host, WIDTH / 2, HEIGHT / 2);
      CHECK(!state.ready && state.output.host == nullptr && state.width == WIDTH / 2);
      ChangeRenderSize(host, WIDTH, HEIGHT);
      state.camera_valid = true;
      state.pixel_texture_0 = reinterpret_cast<uint64_t>(scene.Get());
      twattila::rt_scene::InstallReplayedScene(ruse::ray_tracing::HOST);
      rays = ruse::ray_tracing::State{};
      rays.ground = true;
      rays.objects = true;
      rays.proxy_queue = &proxy_queue;
      rays.toward_sun = {static_cast<float>(toward_sun[0]), static_cast<float>(toward_sun[1]), static_cast<float>(toward_sun[2])};
      replay.enabled = true;
      replay.rays = true;
      replay.recording = true;
      state.ray_tracing = true;
      state.scene_depth = reinterpret_cast<uint64_t>(depth_surface.Get());
      const auto prepass_depth = reinterpret_cast<uint64_t>(depth_surface.Get());
      const float far_depth = 1.f;
      struct Count {
        size_t shadowed_right = 0;
        size_t shadowed_wrong = 0;
        size_t lit_right = 0;
        size_t lit_wrong = 0;
        double lit_red = 0;
        bool replaced = false;
        size_t object_alpha_wrong = 0;
        size_t object_shadowed = 0;  // where the plateau blocks the sun: alpha 1 (the objects take the rays' shadow)
      };
      // One frame as the game draws it: the present (rt_core's frame, last frame's draws to the replay, this frame's
      // recording), the pre-pass (the ground and the plateau, with `tiles`, recorded as scene draws), the camera pass, the
      // mask's copy (the game's shadow-map term: 0.5 everywhere), the trace point at the main pass's clear, the bloom's
      // anti-aliasing (the bridge ready, the rays' inputs then); true when the rays traced it.
      std::vector<Ground> tiles;
      std::optional<Ground> wall;      // 12d's, in the plateau's place
      double depth_scale_error = 0;    // the traces' requests: | |clip w's row| - 1 |, their jitter against the drawn one
      double jitter_error = 0;         // (pixels), and the same without the request's words
      double jitter_error_without = 1;
      double ahead_error = 0;  // the view depth of a point 50 m ahead, metres
      std::array<float, 16> drawn = VIEW_PROJECTION;  // the pre-pass's camera as drawn (OnDraw's jitter)
      std::function<void()> frame_start;  // 12e's draws: the frame's first, and the main pass's after the trace point
      std::function<void()> main_pass;
      std::function<void()> cards;  // 12f's draws, in the plateau's place
      const auto play_frame = [&] {
        bridge::OnPresent(host);
        state.scene_depth = prepass_depth;  // as the scene draws set it (OnDraw): Evaluate makes the helper's set with the rays' textures
        ruse::ray_tracing::OnPresent();
        {
          // Timed as addon.cpp times it (rt_core's profile on: 12b).
          const twattila::rt_scene::internal::CpuTime timed(ruse::ray_tracing::Timed(&rays.steps.replay));
          ruse::replay::Replay(std::span<const float>(state.camera).subspan(16, 16));
        }
        replay.recording = ruse::ray_tracing::SceneWanted();
        rays.sun_frame = state.frame;
        if (frame_start) frame_start();
        // The pre-pass: the ground and the plateau into its target and depth (recorded as scene draws; jittered as
        // OnDraw jitters them: rows 0 and 1 += the offset x row 3), the camera pass, the mask's copy (the game's
        // shadow-map term: 0.5 everywhere).
        drawn = VIEW_PROJECTION;
        if (state.ready && !state.reset) {
          for (size_t column = 0; column < 4; ++column) {
            drawn[column] += 2.f * state.jitter[0] / static_cast<float>(WIDTH) * VIEW_PROJECTION[12 + column];
            drawn[4 + column] -= 2.f * state.jitter[1] / static_cast<float>(HEIGHT) * VIEW_PROJECTION[12 + column];
          }
          state.jittered_frame = state.frame;
        }
        ruse::ray_tracing::CloseSpriteLayers(host);  // as addon.cpp OnBridgeBindTargets: else the clear below empties 12e's layers too
        host->SetRenderTarget(0, scratch_surface.Get());
        host->SetDepthStencilSurface(depth_surface.Get());
        host->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, far_depth, 0);
        host->SetRenderState(D3DRS_ZENABLE, TRUE);
        host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        DrawGround(host, ground_draw, flat_ps.Get(), ground, &drawn, VIEW_PROJECTION);
        if (wall.has_value()) {
          DrawGround(host, ground_draw, flat_ps.Get(), *wall, &drawn, VIEW_PROJECTION, WALL_QUAD);
        } else if (!cards) {
          DrawGround(host, ground_draw, flat_ps.Get(), plateau, &drawn, VIEW_PROJECTION);
        }
        if (replay.recording) {
          record(ground);
          if (wall.has_value()) {
            record(*wall, WALL_CORNERS);
          } else if (cards) {
            cards();
          } else {
            record(plateau);
          }
          for (const Ground& tile : tiles) record(tile, GRID, GRID_INDICES, GRID_INDEX_COUNT);
        }
        host->ColorFill(mask_surface.Get(), nullptr, D3DCOLOR_ARGB(255, 128, 128, 128));
        state.render_target = reinterpret_cast<uint64_t>(scratch_surface.Get());
        state.depth_stencil = prepass_depth;
        ruse::ray_tracing::OnCameraPass();
        ruse::ray_tracing::OnCopyTextureRegion(&command_list, {state.render_target}, 0, nullptr, {reinterpret_cast<uint64_t>(mask.Get())}, 0, nullptr,
                                               reshade::api::filter_mode::min_mag_mip_linear);
        // The trace point: the main pass's clear of the pre-pass's depth.
        ruse::ray_tracing::OnClearDepthStencilView(&command_list, {prepass_depth}, &far_depth, nullptr, 0, nullptr);
        if (const auto* request = twattila::dlaa_bridge::bridge.shared; request != nullptr && rays.visibility_frame == state.frame) {
          const float* camera = request->rt_view_projection;
          const auto along_view = [&](int row) {
            return (static_cast<double>(camera[row * 4]) * camera[12]) + (static_cast<double>(camera[(row * 4) + 1]) * camera[13])
                   + (static_cast<double>(camera[(row * 4) + 2]) * camera[14]);
          };
          const std::array<double, 2> held = {along_view(0) * 0.5 * WIDTH, along_view(1) * -0.5 * HEIGHT};
          const std::array<float, 2> jitter = bridge::DrawnJitter();
          CHECK((request->rt_scene_flags & twattila::dlaa_bridge::RT_SCENE_JITTER) != 0);
          depth_scale_error = std::max(depth_scale_error, std::abs(std::sqrt(along_view(3)) - 1));
          double ahead = camera[15];
          std::array<double, 16> view_projection = {};
          std::array<double, 3> eye = {};
          CHECK(bridge::CurrentCamera(&view_projection, &eye));
          for (int axis = 0; axis < 3; ++axis) ahead += camera[12 + axis] * ((eye[axis] + (5000.0 * view_projection[12 + axis])) * 0.01);
          ahead_error = std::max(ahead_error, std::abs(ahead - 50));
          jitter_error = std::max({jitter_error, std::abs(held[0] + request->jitter_x - jitter[0]), std::abs(held[1] + request->jitter_y - jitter[1])});
          jitter_error_without = std::min({jitter_error_without, std::abs(held[0] - jitter[0]), std::abs(held[1] - jitter[1])});
        }
        if (main_pass) {
          main_pass();
          ruse::ray_tracing::OnBloomStart(&command_list);
        }
        host->SetDepthStencilSurface(nullptr);
        host->BeginScene();
        {
          const twattila::rt_scene::internal::CpuTime timed(ruse::ray_tracing::Timed(&rays.steps.evaluate));
          bridge::Evaluate(&command_list, __bridge_quad, __bridge_prepare, __bridge_writeback);
        }
        host->EndScene();
        if (main_pass) ruse::ray_tracing::OnBloom(&command_list);
        return rays.visibility_frame == state.frame;
      };
      // 12f. Cut-outs in the rays.
      if (cut_outs_alone) {
        constexpr UINT SHEET = 2048;
        constexpr UINT CELL_TEXELS = SHEET / 4;
        // A mask at (u, v) of its cell: a window that is not the same mirrored or upside down, another one, a ramp of alpha 0 to 1 over v
        // (two texels a step), nothing, everything.
        enum class Picture : uint8_t { WINDOW, OTHER_WINDOW, RAMP, EMPTY, FULL };
        const auto alpha_of = [](Picture picture, double u, double v) -> int {
          switch (picture) {
            case Picture::WINDOW:       return (u > 0.2 && u < 0.5 && v > 0.15 && v < 0.45) ? 0 : 255;
            case Picture::OTHER_WINDOW: return (u > 0.55 && u < 0.85 && v > 0.5 && v < 0.8) ? 0 : 255;
            case Picture::RAMP:         return static_cast<int>(v * 256.0);
            case Picture::EMPTY:        return 0;
            default:                    return 255;
          }
        };
        // A sheet of 4 x 4 cells (or one picture whole), filled as the game fills its textures: UpdateTexture, which ReShade reports before.
        const auto fill = [&](IDirect3DTexture9* sheet, const std::array<Picture, 16>& pictures, UINT cells) {
          ComPtr<IDirect3DTexture9> upload;
          REQUIRE(SUCCEEDED(host->CreateTexture(SHEET, SHEET, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, upload.GetAddressOf(), nullptr)));
          D3DLOCKED_RECT locked = {};
          REQUIRE(SUCCEEDED(upload->LockRect(0, &locked, nullptr, 0)));
          const UINT size = SHEET / cells;
          for (UINT y = 0; y < SHEET; ++y) {
            auto* const row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(locked.pBits) + (static_cast<size_t>(y) * locked.Pitch));
            for (UINT x = 0; x < SHEET; ++x) {
              const int alpha = alpha_of(pictures[((y / size) * cells) + (x / size)], ((x % size) + 0.5) / size, ((y % size) + 0.5) / size);
              row[x] = (static_cast<uint32_t>(alpha) << 24) | 0x00808080u;
            }
          }
          upload->UnlockRect(0);
          ruse::replay::OnCopyResource(&command_list, {reinterpret_cast<uint64_t>(upload.Get())}, {reinterpret_cast<uint64_t>(sheet)});
          REQUIRE(SUCCEEDED(host->UpdateTexture(upload.Get(), sheet)));
        };
        const auto make_sheet = [&] {
          ComPtr<IDirect3DTexture9> sheet;
          REQUIRE(SUCCEEDED(host->CreateTexture(SHEET, SHEET, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, sheet.GetAddressOf(), nullptr)));
          return sheet;
        };
        using enum Picture;
        // Beside each window nothing, under each ramp everything: a mask from the wrong cell can't pass.
        const ComPtr<IDirect3DTexture9> sheet = make_sheet();
        fill(sheet.Get(), {EMPTY, EMPTY, EMPTY, EMPTY, EMPTY, WINDOW, EMPTY, OTHER_WINDOW, EMPTY, EMPTY, EMPTY, EMPTY, FULL, RAMP, FULL, EMPTY}, 4);
        constexpr std::array<uint8_t, 4> WINDOW_CELL = {64, 64, 63, 63};
        constexpr std::array<uint8_t, 4> OTHER_CELL = {192, 64, 63, 63};
        constexpr std::array<uint8_t, 4> RAMP_CELL = {64, 192, 63, 63};
        const ComPtr<IDirect3DTexture9> whole = make_sheet();
        std::array<Picture, 16> pictures = {};
        pictures.fill(WINDOW);
        fill(whole.Get(), pictures, 1);
        const ComPtr<IDirect3DTexture9> refilled = make_sheet();
        pictures.fill(EMPTY);
        fill(refilled.Get(), pictures, 1);
        const ComPtr<IDirect3DTexture9> uncopied = make_sheet();
        fill(uncopied.Get(), pictures, 1);
        const ComPtr<IDirect3DTexture9> nothing = make_sheet();
        fill(nothing.Get(), pictures, 1);

        constexpr uint32_t CELL_VS = 0xD5E3CD80;          // the UV inside its cell; the texel size in c10
        constexpr uint32_t WRAPPED_VS = 0x5B30FD32;       // the UV wrapped inside its cell
        constexpr uint32_t WHOLE_WRAPPED_VS = 0x68DBF15F;  // the UV wrapped in the whole texture
        struct Card {
          const char* row = "";
          const char* what = "";
          uint32_t vertex_shader = CELL_VS;
          uint32_t pixel_shader = 0;
          IDirect3DTexture9* texture = nullptr;
          std::array<std::array<uint8_t, 4>, 2> cells = {ruse::replay::WHOLE_SHEET, ruse::replay::WHOLE_SHEET};  // its two triangles'
          std::array<Picture, 2> pictures = {FULL, FULL};  // what the CPU expects under each triangle
          float repeat = 1.f;
          bool clamped = false;
          double edge = -1;     // a ramp's: where its shadow begins, in parts of the card
          int factor = -1;      // the pixel constant whose w its alpha is multiplied by
          float strength = 1.f;
          bool in_slot_1 = false;
          bool mixed = false;   // a triangle with two cells
        };
        // The ramp's alpha is two texels a step: at the middle of texel 2 x reference it reaches the reference; 0.1 lies between two steps.
        constexpr double EDGE_HALF = 254.5 / 512.0;
        constexpr double EDGE_OWN_TEST = 52.0 / 512.0;
        constexpr double EDGE_WEAKER = 340.5 / 512.0;  // 170 / 255
        std::vector<Card> list = {
            {.row = "a", .what = "a window in its cell", .pixel_shader = 0x15FAE7FA, .texture = sheet.Get(), .cells = {WINDOW_CELL, WINDOW_CELL}, .pictures = {WINDOW, WINDOW}},
            {.row = "b", .what = "a ramp, cut at 127 / 255", .pixel_shader = 0x15FAE7FA, .texture = sheet.Get(), .cells = {RAMP_CELL, RAMP_CELL}, .edge = EDGE_HALF},
            {.row = "c", .what = "the team's colour in the alpha: solid", .pixel_shader = 0x2A6BD488, .texture = sheet.Get(), .cells = {WINDOW_CELL, WINDOW_CELL}},
            {.row = "d", .what = "a ramp, its shader's own test at 0.1", .pixel_shader = 0x60449EDB, .texture = sheet.Get(), .cells = {RAMP_CELL, RAMP_CELL}, .edge = EDGE_OWN_TEST},
            {.row = "e", .what = "solid with row a's vertex shader", .pixel_shader = 0x9153A643, .texture = sheet.Get(), .cells = {WINDOW_CELL, WINDOW_CELL}},
            {.row = "f", .what = "a mask filled later", .pixel_shader = 0x15FAE7FA, .texture = refilled.Get(), .pictures = {EMPTY, EMPTY}},
            {.row = "h", .what = "its cell three times", .vertex_shader = WRAPPED_VS, .pixel_shader = 0x570779B9, .texture = sheet.Get(), .cells = {WINDOW_CELL, WINDOW_CELL}, .pictures = {WINDOW, WINDOW}, .repeat = 3.f},
            {.row = "i", .what = "the whole texture three times", .vertex_shader = WHOLE_WRAPPED_VS, .pixel_shader = 0x570779B9, .texture = whole.Get(), .pictures = {WINDOW, WINDOW}, .repeat = 3.f},
            {.row = "j", .what = "the mask at s1", .pixel_shader = 0x070D8866, .texture = sheet.Get(), .cells = {WINDOW_CELL, WINDOW_CELL}, .pictures = {WINDOW, WINDOW}, .in_slot_1 = true},
            {.row = "k1", .what = "the highlight at 1", .pixel_shader = 0x0034C133, .texture = sheet.Get(), .cells = {RAMP_CELL, RAMP_CELL}, .edge = EDGE_OWN_TEST, .factor = 10},
            {.row = "k2", .what = "the highlight at 0.4: not in the picture", .pixel_shader = 0x0034C133, .texture = sheet.Get(), .cells = {RAMP_CELL, RAMP_CELL}, .pictures = {EMPTY, EMPTY}, .factor = 10, .strength = 0.4f},
            {.row = "n", .what = "a mask that wasn't copied: solid", .pixel_shader = 0x15FAE7FA, .texture = uncopied.Get()},
            {.row = "p", .what = "two cells in a triangle: solid", .pixel_shader = 0x15FAE7FA, .texture = sheet.Get(), .cells = {WINDOW_CELL, OTHER_CELL}, .mixed = true},
            {.row = "q", .what = "a ramp under a factor", .pixel_shader = 0x9240DCD6, .texture = sheet.Get(), .cells = {RAMP_CELL, RAMP_CELL}, .edge = EDGE_HALF, .factor = 9},
            {.row = "s1", .what = "a cell a triangle", .pixel_shader = 0x15FAE7FA, .texture = sheet.Get(), .cells = {WINDOW_CELL, OTHER_CELL}, .pictures = {WINDOW, OTHER_WINDOW}},
            {.row = "s2", .what = "wrapped, two cells: solid", .vertex_shader = WRAPPED_VS, .pixel_shader = 0x570779B9, .texture = sheet.Get(), .cells = {WINDOW_CELL, OTHER_CELL}},
            {.row = "t1", .what = "wrapped, one cell", .vertex_shader = WRAPPED_VS, .pixel_shader = 0x570779B9, .texture = sheet.Get(), .cells = {WINDOW_CELL, WINDOW_CELL}, .pictures = {WINDOW, WINDOW}},
            {.row = "t2", .what = "wrapped, another cell of the same sheet", .vertex_shader = WRAPPED_VS, .pixel_shader = 0x570779B9, .texture = sheet.Get(), .cells = {OTHER_CELL, OTHER_CELL}, .pictures = {OTHER_WINDOW, OTHER_WINDOW}},
            {.row = "w1", .what = "the sampler wraps", .pixel_shader = 0x15FAE7FA, .texture = whole.Get(), .pictures = {WINDOW, WINDOW}, .repeat = 2.f},
            {.row = "w2", .what = "the sampler clamps", .pixel_shader = 0x15FAE7FA, .texture = whole.Get(), .pictures = {WINDOW, WINDOW}, .repeat = 2.f, .clamped = true},
        };

        // Six corners a card (its triangles share none): the place in the card, the UV as the game's vertices hold it, the cell.
        struct Corner {
          std::array<float, 3> position;
          std::array<float, 2> uv;
          std::array<uint8_t, 4> cell;
          std::array<float, 3> normal;
        };
        constexpr uint64_t CARD_DECLARATION = 0xDEC3;
        constexpr uint64_t CARD_DECLARATION_SWAPPED = 0xDEC4;
        constexpr uint64_t CARD_CORNERS = 0xB0F7;
        constexpr uint64_t CARD_CORNERS_SWAPPED = 0xB0F8;
        constexpr uint64_t CARD_INDICES = 0xB0F9;
        std::vector<Corner> corners;
        std::vector<Corner> swapped_corners;
        std::vector<uint16_t> indices;
        for (const Card& card : list) {
          for (size_t index = 0; index < 6; ++index) {
            const float x = (QUAD_INDICES[index] & 1) != 0 ? 1.f : 0.f;
            const float y = QUAD_INDICES[index] > 1 ? 1.f : 0.f;
            // The cell's own UV has its v from -1 to 0 (output.uv = (uv + (-0.5, 0.5)) x inset + 0.5).
            const float down = (card.vertex_shader == CELL_VS) ? -1.f : 0.f;
            corners.push_back({.position = {x, y, 0.f},
                               .uv = {x * card.repeat, (y * card.repeat) + down},
                               .cell = card.cells[(card.mixed ? index % 2 : index / 3)],
                               .normal = {0.f, 0.f, 1.f}});
            indices.push_back(static_cast<uint16_t>(indices.size()));
            swapped_corners.push_back(corners.back());
            std::swap(swapped_corners.back().cell[0], swapped_corners.back().cell[2]);
          }
        }
        const auto bytes_of = [](const auto& items) {
          const auto* const bytes = reinterpret_cast<const uint8_t*>(items.data());
          return std::vector<uint8_t>(bytes, bytes + (items.size() * sizeof(items[0])));
        };
        mirror(CARD_CORNERS, bytes_of(corners));
        mirror(CARD_CORNERS_SWAPPED, bytes_of(swapped_corners));
        mirror(CARD_INDICES, bytes_of(indices));
        for (const auto& [handle, cell_format] : {std::pair{CARD_DECLARATION, reshade::api::format::r8g8b8a8_unorm},
                                                  std::pair{CARD_DECLARATION_SWAPPED, reshade::api::format::b8g8r8a8_unorm}}) {
          std::array<reshade::api::input_element, 4> elements = {{
              {.semantic = "POSITION", .semantic_index = 0, .format = reshade::api::format::r32g32b32_float, .offset = offsetof(Corner, position)},
              {.semantic = "TEXCOORD", .semantic_index = 0, .format = reshade::api::format::r32g32_float, .offset = offsetof(Corner, uv)},
              {.semantic = "TEXCOORD", .semantic_index = 1, .format = cell_format, .offset = offsetof(Corner, cell)},
              {.semantic = "NORMAL", .semantic_index = 0, .format = reshade::api::format::r32g32b32_float, .offset = offsetof(Corner, normal)},
          }};
          const reshade::api::pipeline_subobject input = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = 4, .data = elements.data()};
          ruse::replay::OnInitPipeline(&game_device, {}, 1, &input, {handle});
        }

        constexpr double CARD_SIZE = 2200;
        constexpr double CARD_PITCH = 2700;
        constexpr double CARD_HEIGHT = 200;
        constexpr size_t CARDS_A_ROW = 5;
        const auto corner_of = [&](size_t index) {
          return std::array<double, 2>{
              (0.5 * (static_cast<double>(ground.box_min[0]) + ground.box_max[0])) + ((static_cast<double>(index % CARDS_A_ROW) - 2.5) * CARD_PITCH),
              (0.5 * (static_cast<double>(ground.box_min[1]) + ground.box_max[1])) + ((static_cast<double>(index / CARDS_A_ROW) - 2.0) * CARD_PITCH)};
        };
        const auto shader_of = [](uint32_t hash) {
          const auto found = std::ranges::lower_bound(ruse::replay::SHADERS, hash, {}, &ruse::replay::ReplayShader::hash);
          REQUIRE(found != ruse::replay::SHADERS.end() && found->hash == hash);
          return &*found;
        };
        using reshade::api::dynamic_state;
        const auto set_states = [&](bool tested) {
          constexpr std::array<dynamic_state, 8> STATES = {
              dynamic_state::primitive_topology, dynamic_state::blend_enable, dynamic_state::depth_enable, dynamic_state::depth_write_mask,
              dynamic_state::render_target_write_mask, dynamic_state::alpha_test_enable, dynamic_state::alpha_reference_value, dynamic_state::alpha_func};
          const std::array<uint32_t, 8> values = {static_cast<uint32_t>(reshade::api::primitive_topology::triangle_list), 0, 1, 1, 0xF, tested ? 1u : 0u, 127,
                                                  static_cast<uint32_t>(reshade::api::compare_op::greater_equal)};
          ruse::replay::OnBindPipelineStates(&command_list, STATES.size(), STATES.data(), values.data());
        };
        const Matrix camera_rows = ToDouble(VIEW_PROJECTION);
        const auto draw_card = [&](size_t index, uint32_t vertex_shader, const std::array<double, 2>& at, float scroll = 0.f) {
          const Card& card = list[index];
          const Matrix world = {CARD_SIZE, 0, 0, at[0], 0, CARD_SIZE, 0, at[1], 0, 0, 1, ground.height + CARD_HEIGHT, 0, 0, 0, 1};
          std::array<float, 1024> constants = {};
          const std::array<float, 16> world_rows = ToFloat(world);
          if (vertex_shader == CELL_VS) {
            std::ranges::copy(ToFloat(Multiply(camera_rows, world)), constants.begin());
            const std::array<float, 4> texel = {1.f / SHEET, 1.f / SHEET, SHEET, SHEET};
            std::ranges::copy(texel, constants.begin() + (10 * 4));
          } else {
            std::ranges::copy(VIEW_PROJECTION, constants.begin());
            std::copy_n(world_rows.begin(), 12, constants.begin() + ((vertex_shader == WHOLE_WRAPPED_VS ? 4 : 8) * 4));
            constants[(13 * 4) + 1] = scroll;
          }
          bridge::OnPushConstants(2, 0, static_cast<uint32_t>(constants.size()), constants.data());
          if (card.factor >= 0) {
            bridge::OnPushConstants(5, static_cast<uint32_t>((card.factor * 4) + 3), 1, &card.strength);
          }
          state.pixel_texture_0 = reinterpret_cast<uint64_t>(card.in_slot_1 ? nothing.Get() : card.texture);
          state.pixel_texture_1 = reinterpret_cast<uint64_t>(card.in_slot_1 ? card.texture : nothing.Get());
          const DWORD address = card.clamped ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP;
          state.sampler_address = {{{address, address}, {D3DTADDRESS_WRAP, D3DTADDRESS_WRAP}}};
          ruse::replay::Record(shader_of(vertex_shader), card.pixel_shader, 6, static_cast<uint32_t>(index * 6), 0);
        };
        const auto bind_card_buffers = [&] {
          constexpr reshade::api::resource BUFFER = {CARD_CORNERS};
          constexpr uint64_t OFFSET = 0;
          constexpr uint32_t STRIDE = sizeof(Corner);
          ruse::replay::OnBindPipeline(&command_list, reshade::api::pipeline_stage::input_assembler, {CARD_DECLARATION});
          ruse::replay::OnBindVertexBuffers(&command_list, 0, 1, &BUFFER, &OFFSET, &STRIDE);
          ruse::replay::OnBindIndexBuffer(&command_list, {CARD_INDICES}, 0, 2);
        };
        cards = [&] {
          const uint64_t bound = state.pixel_texture_0;
          bind_card_buffers();
          set_states(true);
          for (size_t index = 0; index < list.size(); ++index) {
            draw_card(index, list[index].vertex_shader, corner_of(index));
          }
          set_states(false);
          state.pixel_texture_0 = bound;
          // Row n: its mask never gets its copy.
          std::erase_if(replay.new_masks, [&](const auto& made) { return made->source.Get() == uncopied.Get(); });
        };

        // Each ground pixel's card and place in it (on its way to the sun), once: parts of the card.
        struct Seen {
          size_t pixel = 0;
          double u = 0;
          double v = 0;
        };
        std::vector<std::vector<Seen>> seen(list.size());
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            const GroundHit hit = HitGround(inverse, ground, x, y);
            if (hit.inside < 0.005) continue;
            for (size_t index = 0; index < list.size(); ++index) {
              const std::array<double, 2> at = corner_of(index);
              const double u = (hit.point[0] + (CARD_HEIGHT * toward_sun[0] / toward_sun[2]) - at[0]) / CARD_SIZE;
              const double v = (hit.point[1] + (CARD_HEIGHT * toward_sun[1] / toward_sun[2]) - at[1]) / CARD_SIZE;
              if (u > 0.02 && u < 0.98 && v > 0.02 && v < 0.98) {
                seen[index].push_back({.pixel = (static_cast<size_t>(y) * WIDTH) + x, .u = u, .v = v});
                break;
              }
            }
          }
        }
        // Whether the card blocks the sun at (u, v): 1, 0, or -1 within MARGIN of an edge.
        const auto blocks = [&](const Card& card, double u, double v) {
          constexpr double MARGIN = 0.012;
          int answer = -2;
          for (const auto& [du, dv] : {std::pair{0.0, 0.0}, {MARGIN, 0.0}, {-MARGIN, 0.0}, {0.0, MARGIN}, {0.0, -MARGIN}, {MARGIN, MARGIN}, {-MARGIN, -MARGIN},
                                       {MARGIN, -MARGIN}, {-MARGIN, MARGIN}}) {
            const double x = u + du;
            const double y = v + dv;
            const auto in_mask = [&](double at) {
              const double repeated = at * card.repeat;
              return card.clamped ? std::clamp(repeated, 0.001, 0.999) : repeated - std::floor(repeated);
            };
            // The quad's diagonal runs from (1, 0) to (0, 1).
            const int here = alpha_of(card.pictures[x + y < 1.0 ? 0 : 1], in_mask(x), in_mask(y)) >= 127 ? 1 : 0;
            if (answer != -2 && answer != here) return -1;
            answer = here;
          }
          return answer;
        };
        // The last frame's shadows, row by row. False: `row` (all rows without one) isn't right; said when `say`.
        const auto rows_right = [&](std::string_view stage, bool say, std::string_view row = {}) {
          const std::vector<uint8_t> sun = ReadHost(host, rays.visibility.host_surface.Get(), 4);
          bool all = true;
          for (size_t index = 0; index < list.size(); ++index) {
            const Card& card = list[index];
            if (!row.empty() && row != card.row) continue;
            bool right = false;
            std::string numbers;
            if (card.edge >= 0) {
              // The ramp is nothing before its edge: as many of the pixels are lit as lie before it.
              double lit = 0;
              std::vector<double> places;
              for (const Seen& pixel : seen[index]) {
                lit += Float(sun, pixel.pixel);
                places.push_back(pixel.v);
              }
              std::ranges::sort(places);
              const double edge = places.empty() ? -1 : places[std::min(static_cast<size_t>(lit), places.size() - 1)];
              right = places.size() > 100 * SCENE_AREA / 9 && std::abs(edge - card.edge) <= 2.0 / 512.0;
              numbers = std::format("the edge at {:.4f}, wanted {:.4f} (within {:.4f}), {} pixels", edge, card.edge, 2.0 / 512.0, places.size());
            } else {
              std::array<size_t, 2> wanted = {};
              std::array<size_t, 2> met = {};
              for (const Seen& pixel : seen[index]) {
                const int blocked = blocks(card, pixel.u, pixel.v);
                if (blocked < 0) continue;
                ++wanted[blocked];
                const float light = Float(sun, pixel.pixel);
                met[blocked] += (blocked == 1 ? light < 0.25f : light > 0.75f) ? 1 : 0;
              }
              const bool holes = card.pictures[0] == WINDOW || card.pictures[0] == EMPTY;
              const bool solid_part = card.pictures[0] != EMPTY;
              right = met[0] * 100 >= wanted[0] * 95 && met[1] * 100 >= wanted[1] * 95 && (!holes || wanted[0] > SCENE_AREA)
                      && (!solid_part || wanted[1] > 10 * SCENE_AREA);
              numbers = std::format("lit {} of {}, dark {} of {}", met[0], wanted[0], met[1], wanted[1]);
            }
            if (say) {
              std::printf("%s row %s (%s): %s%s\n", right ? "  " : "FAIL", card.row, card.what, numbers.c_str(), std::format("; {}", stage).c_str());
              if (!right) ++failures;
            }
            all = all && right;
          }
          return all;
        };
        const auto play_traced = [&](size_t count) {
          size_t frames = 0;
          for (const ULONGLONG began = GetTickCount64(); frames < count && GetTickCount64() - began < 120000;) {
            if (play_frame()) {
              ++frames;
            } else {
              Sleep(1);
            }
          }
          CHECK(frames == count);
        };
        const auto lines_with = [](std::string_view text) {
          return std::ranges::count_if(logged, [&](const std::string& line) { return line.find(text) != std::string::npos; });
        };
        const auto card_of = [&](std::string_view row) -> Card& { return *std::ranges::find_if(list, [&](const Card& card) { return row == card.row; }); };

        // The CPU's steps at the game's scene draw count (12b's 1,654 still and 152 moving draws), solid and cut out: alone on the PC, no bar.
        if (cut_outs_bench) {
          const size_t card = static_cast<size_t>(&card_of("a") - list.data());
          twattila::rt_scene::StartProfile();
          LARGE_INTEGER frequency;
          QueryPerformanceFrequency(&frequency);
          float moved = 0.f;
          int64_t record_ticks = 0;
          for (const uint32_t pixel_shader : {0x9153A643u, 0x15FAE7FAu, 0x9153A643u, 0x15FAE7FAu}) {
            cards = [&] {
              LARGE_INTEGER began;
              QueryPerformanceCounter(&began);
              const uint64_t bound = state.pixel_texture_0;
              bind_card_buffers();
              set_states(true);
              const std::array<IDirect3DTexture9*, 4> masks = {sheet.Get(), whole.Get(), refilled.Get(), nothing.Get()};
              moved += 40.f;
              for (size_t draw = 0; draw < 1654 + 152; ++draw) {
                list[card].pixel_shader = pixel_shader;
                list[card].texture = masks[draw % masks.size()];
                draw_card(card, CELL_VS, {ground.box_min[0] + (static_cast<double>(draw % 43) * 380.0) + (draw < 1654 ? 0.f : moved),
                                          ground.box_min[1] + (static_cast<double>(draw / 43) * 380.0)});
              }
              set_states(false);
              state.pixel_texture_0 = bound;
              LARGE_INTEGER ended;
              QueryPerformanceCounter(&ended);
              record_ticks += ended.QuadPart - began.QuadPart;
            };
            play_traced(40);
            rays.steps = {};
            record_ticks = 0;
            play_traced(300);
            const ruse::ray_tracing::State::Steps& steps = rays.steps;
            const auto step_ms = [&](int64_t ticks) {
              return 1000.0 * static_cast<double>(ticks) / static_cast<double>(frequency.QuadPart) / static_cast<double>(std::max(steps.frames, 1u));
            };
            std::printf("BENCH %s: %u frames, %u cut out, ms a frame: frame %.3f, record %.3f, replay %.3f, ground passes %.3f (capture %.3f, trace request %.3f)\n",
                        pixel_shader == 0x15FAE7FAu ? "cut out" : "solid", steps.frames, replay.previous_counts.cut_outs, step_ms(steps.frame),
                        step_ms(record_ticks), step_ms(steps.replay), step_ms(steps.ground), step_ms(steps.capture), step_ms(steps.trace));
          }
          std::exit(failures == 0 ? 0 : 1);
        }

        play_traced(1);
        std::printf("12f: %zu cards, %u cut out, %u solid instead, %zu masks\n", list.size(), replay.previous_counts.cut_outs, replay.previous_counts.solid_masks,
                    replay.masks.size());
        rows_right("the first traced frame", true);
        // Row n's texture alone; p, s2: their cells.
        CHECK(replay.previous_counts.solid_masks == 3);
        CHECK(lines_with("a cut-out stays solid in the rays") == 3 && lines_with("its mask wasn't copied") == 1
              && lines_with("its cells can't be used") == 1 && lines_with("its tiles are of more than one cell") == 1);
        play_traced(ruse::replay::PLACE_STILL_FRAMES + 8);
        rows_right("kept still", true);

        // Row f: its texture filled, 20 frames later once more with the window elsewhere; row q: its factor to 0.75 with the first.
        for (const Picture picture : {WINDOW, OTHER_WINDOW}) {
          pictures.fill(picture);
          fill(refilled.Get(), pictures, 1);
          card_of("f").pictures = {picture, picture};
          card_of("q").strength = 0.75f;
          card_of("q").edge = EDGE_WEAKER;
          play_traced(ruse::replay::PLACE_STILL_FRAMES + 2);
          rows_right(picture == WINDOW ? "18 frames after f's first fill and q's change" : "18 frames after f's second fill", true);
          play_traced(4);
        }

        // Row o: a D3D9 Reset and the proxy's end between two frames: no mask, no recorded draw and nothing of ours holds the game's textures.
        const uint64_t scene_texture = state.pixel_texture_0;
        ruse::bridge::Release();
        ruse::ray_tracing::ReleaseHost();
        ruse::replay::ReleaseMasks();
        state.camera_valid = true;  // the next camera pass's
        state.pixel_texture_0 = scene_texture;
        CHECK(replay.masks.empty() && replay.new_masks.empty());
        const bool row_o = std::ranges::none_of(replay.previous, [](const auto& draw) { return draw.cut_out != nullptr || draw.mask != nullptr; });
        sheet->AddRef();
        const ULONG held = sheet->Release();
        std::printf("%s row o (ReleaseMasks): no recorded draw keeps its mask: %s, the game's sheet held %lu times (by this test: 1)\n", row_o && held == 1 ? "  " : "FAIL",
                    row_o ? "right" : "wrong", held);
        if (!row_o || held != 1) ++failures;
        ruse::replay::OnDestroyDevice(&proxy_device);
        play_traced(ruse::replay::PLACE_STILL_FRAMES + 2);
        rows_right("after ReleaseMasks and the proxy's end", true);

        // Row l: a long still time (rt_core lets go of what it hasn't seen for 10 s, the helper of a mesh not drawn for 300 frames).
        if (!cut_outs_short) {
          const ULONGLONG began = GetTickCount64();
          size_t frames = 0;
          while (frames < 900 || GetTickCount64() - began < 15000) {
            frames += play_frame() ? 1 : 0;
          }
          std::printf("12f: %zu more traced frames in %llu ms\n", frames, GetTickCount64() - began);
          rows_right("row l: after a long still time", true);
        }
        cards = {};

        // Row r, no trace: a tile that scrolls (0B75F4CA: c13) after 20 still frames is a new placement of the same object.
        {
          const size_t tile = static_cast<size_t>(&card_of("t1") - list.data());
          replay.draws.clear();
          replay.constants.clear();
          replay.recording = true;
          bind_card_buffers();
          set_states(true);
          const auto replay_tile = [&](float scroll) {
            draw_card(tile, 0x0B75F4CA, corner_of(tile), scroll);
            ruse::replay::Replay(std::span<const float>(state.camera).subspan(16, 16));
            REQUIRE(replay.previous.size() == 1);
            const auto& draw = replay.previous[0];
            CHECK(draw.cut_out != nullptr);
            return std::pair{replay.placements.at(draw.place_key)[draw.place_index], draw.placed};
          };
          for (int frame = 0; frame < 20; ++frame) replay_tile(0.f);
          const auto [before, stood] = replay_tile(0.f);
          const auto [after, still] = replay_tile(0.25f);
          const bool right = stood && !still && after.serial != before.serial && after.object == before.object;
          std::printf("%s row r (a scrolled tile): placed %d then %d, serial %u then %u, object %u then %u\n", right ? "  " : "FAIL", stood ? 1 : 0, still ? 1 : 0,
                      before.serial, after.serial, before.object, after.object);
          if (!right) ++failures;
        }
        // Row u, no trace: the same cell as UBYTE4N and as D3DCOLOR.
        {
          ruse::replay::Draw draw = {.shader = shader_of(CELL_VS), .declaration = CARD_DECLARATION, .streams = {CARD_CORNERS}, .strides = {sizeof(Corner)},
                                     .index_buffer = CARD_INDICES, .index_size = 2, .index_count = 6,
                                     .first_index = static_cast<uint32_t>((&card_of("b") - list.data()) * 6)};
          const ruse::replay::Cells bytes = ruse::replay::GetCells(draw);
          draw.declaration = CARD_DECLARATION_SWAPPED;
          draw.streams = {CARD_CORNERS_SWAPPED};
          const ruse::replay::Cells colour = ruse::replay::GetCells(draw);
          const bool right = bytes.kind == ruse::replay::Cells::Kind::ONE && colour.kind == bytes.kind && bytes.cell == RAMP_CELL && colour.cell == RAMP_CELL;
          std::printf("%s row u (the cell as UBYTE4N and as D3DCOLOR): %u %u %u %u and %u %u %u %u\n", right ? "  " : "FAIL", bytes.cell[0], bytes.cell[1],
                      bytes.cell[2], bytes.cell[3], colour.cell[0], colour.cell[1], colour.cell[2], colour.cell[3]);
          if (!right) ++failures;
        }
        ruse::replay::ReleaseMasks();
        rays = ruse::ray_tracing::State{};
        twattila::rt_scene::Update({});
        state = bridge::State{};
        twattila::dlaa_bridge::Shutdown();
        renodx::utils::device_proxy::proxy_device_reshade = nullptr;
        std::printf(failures == 0 ? "PASS\n" : "%d FAILURES\n", failures);
        return failures == 0 ? 0 : 1;
      }
      std::vector<Count> traced;
      const ULONGLONG started = GetTickCount64();
      // Two minutes: the helper's first start on a driver without its pipelines, with other jobs beside it, took over 18 s.
      while (traced.size() < 24 && GetTickCount64() - started < 120000) {
        // The last eight traced frames with Rays Replace Shadow Maps (the first ones keep the game's term: the darker).
        rays.replace_maps = (traced.size() >= 16) ? 1.f : 0.f;
        if (play_frame()) {
          const std::vector<uint8_t> shaded = ReadHost(host, mask_surface.Get(), 4);
          Count count = {.replaced = rays.replace_maps != 0.f};
          size_t lit = 0;
          for (size_t index = 0; index < expected.size(); ++index) {
            if (expected[index] < 0) continue;
            const int red = shaded[(index * 4) + 2];
            if (expected[index] == 0) {
              if (red < 64) {
                ++count.shadowed_right;
              } else {
                ++count.shadowed_wrong;
              }
            } else {
              if (red > 100) {
                ++count.lit_right;
              } else {
                ++count.lit_wrong;
              }
              count.lit_red += red;
              ++lit;
            }
          }
          count.lit_red /= static_cast<double>(std::max<size_t>(lit, 1));
          // The objects' s15: the game's factor x alpha + x (the rays' umbra alone; when replacing the rays x the factor).
          const std::vector<uint8_t> objects = ReadHost(host, rays.object_visibility.host_surface.Get(), 8);
          for (size_t index = 0; index < expected.size(); ++index) {
            const float added = Half(objects, index * 4);
            const float kept = Half(objects, (index * 4) + 3);
            const bool right = count.replaced ? (added == 0.f && kept >= 0.f && kept <= 1.f)
                                              : ((added == 0.f && kept == 1.f) || (kept == 0.f && added < ruse::ray_tracing::OBJECT_BLOCKED));
            if (!right) ++count.object_alpha_wrong;
            // The factor of an object the game's maps leave lit.
            if (expected[index] == 0 && kept + added < ruse::ray_tracing::OBJECT_BLOCKED) ++count.object_shadowed;
          }
          if (traced.empty()) {
            // The rays' start positions (the helper's, metres) against the CPU's ground hits at D3D9's pixel centres in the
            // camera as drawn (the depth's), and the visibility.
            const std::vector<uint8_t> positions = ReadProxy(devices, twattila::dlaa_bridge::bridge.rt_positions.texture.Get(), 16);
            const std::vector<uint8_t> sun = ReadProxy(devices, twattila::dlaa_bridge::bridge.rt_visibility.texture.Get(), 1);
            D3D11_TEXTURE2D_DESC positions_desc = {};
            twattila::dlaa_bridge::bridge.rt_positions.texture->GetDesc(&positions_desc);
            D3D11_TEXTURE2D_DESC sun_desc = {};
            twattila::dlaa_bridge::bridge.rt_visibility.texture->GetDesc(&sun_desc);
            const Matrix drawn_inverse = Inverse(ToDouble(drawn));
            double worst = 0;
            double worst_height = 0;
            double ground_sun = 0;
            size_t ground_pixels = 0;
            for (UINT y = 0; y < HEIGHT; ++y) {
              for (UINT x = 0; x < WIDTH; ++x) {
                const GroundHit hit = HitGround(drawn_inverse, ground, x, y);
                if (hit.inside < 0.02 || HitGround(inverse, plateau, x, y).inside > -0.02) continue;
                const size_t texel = (static_cast<size_t>(y) * positions_desc.Width) + x;
                for (int axis = 0; axis < 3; ++axis) worst = std::max(worst, std::abs(Float(positions, (texel * 4) + axis) - (hit.point[axis] * 0.01)));
                worst_height = std::max(worst_height, std::abs(Float(positions, (texel * 4) + 2) - (hit.point[2] * 0.01)));
                ground_sun += sun[(static_cast<size_t>(y) * sun_desc.Width) + x] / 255.0;
                ++ground_pixels;
              }
            }
            std::printf("Rays' first trace: start positions against the CPU's ground (metres): worst %.4f, height worst %.4f; the ground's "
                        "mean visibility %.3f over %zu pixels (positions %ux%u, visibility %ux%u format %d)\n",
                        worst, worst_height, ground_sun / static_cast<double>(std::max<size_t>(ground_pixels, 1)), ground_pixels, positions_desc.Width,
                        positions_desc.Height, sun_desc.Width, sun_desc.Height, static_cast<int>(sun_desc.Format));
            CHECK(worst < 0.05);
          }
          traced.push_back(count);
        }
        if (traced.empty()) Sleep(5);
      }
      const size_t expected_shadowed = static_cast<size_t>(std::ranges::count(expected, 0));
      const size_t expected_lit = static_cast<size_t>(std::ranges::count(expected, 1));
      std::printf("Rays end to end: %zu traced frames in %llu ms; %s\n", traced.size(), GetTickCount64() - started, twattila::rt_scene::Status().c_str());
      for (const size_t index : {size_t{0}, size_t{15}, traced.size() - 1}) {
        if (index >= traced.size()) continue;
        const Count& count = traced[index];
        std::printf("  traced frame %zu (%s, %s): shadowed %zu of %zu where the plateau blocks the sun (%zu lit there), lit %zu of %zu where it "
                    "doesn't (%zu shadowed), the mask's lit red %.0f (the game's 128); objects' s15 alpha wrong %zu, taken in the shadow %zu\n",
                    index + 1, (index < ruse::replay::PLACE_STILL_FRAMES ? "captured as drawn" : "kept"),
                    (count.replaced ? "the rays replace the maps" : "the darker of the two"), count.shadowed_right, expected_shadowed,
                    count.shadowed_wrong, count.lit_right, expected_lit, count.lit_wrong, count.lit_red, count.object_alpha_wrong,
                    count.object_shadowed);
      }
      CHECK(traced.size() == 24 && expected_shadowed > 100 * SCENE_AREA && expected_lit > 1000 * SCENE_AREA);
      std::printf("  the requests as NRD reads them: clip w's row off a unit by %.5f at most, the jitter by %.5f pixels at most (without the "
                  "request's words by %.3f at least), a point 50 m ahead by %.4f m\n",
                  depth_scale_error, jitter_error, jitter_error_without, ahead_error);
      CHECK(depth_scale_error < 0.005 && jitter_error < 0.001 && jitter_error_without > 0.4 && ahead_error < 0.1);
      for (const Count& count : traced) {
        CHECK(count.shadowed_right * 10 >= expected_shadowed * 9 && count.lit_right * 100 >= expected_lit * 99);
        // Lit: the game's 0.5 (replacing: the maps' forests, times the rays' 1).
        CHECK(std::abs(count.lit_red - 128.0) < 2.0);
        CHECK(count.object_alpha_wrong == 0 && count.object_shadowed * 10 >= expected_shadowed * 9);
      }

      // Rays Replace Shadow Maps without the object shadows, whose shaders leave the maps' casters out: it does nothing, the ground
      // keeps the darker of the two, never both multiplied (they part in the sun's soft edge).
      rays.replace_maps = 1.f;
      rays.objects = false;
      size_t edge = 0;
      size_t unlike_darker = 0;
      bool played = false;
      for (const ULONGLONG began = GetTickCount64(); !played && GetTickCount64() - began < 60000;) {
        played = play_frame();
        if (!played) Sleep(1);
      }
      if (played) {
        const std::vector<uint8_t> shaded = ReadHost(host, mask_surface.Get(), 4);
        const std::vector<uint8_t> sun = ReadHost(host, rays.visibility.host_surface.Get(), 4);
        for (size_t index = 0; index < expected.size(); ++index) {
          const float seen = 255.f * Float(sun, index);
          edge += (seen > 25.f && seen < 230.f) ? 1 : 0;
          unlike_darker += (std::abs(static_cast<float>(shaded[(index * 4) + 2]) - std::min(seen, 128.f)) <= 1.f) ? 0 : 1;
        }
      }
      std::printf("Rays Replace Shadow Maps without the object shadows: %zu pixels in the soft edge, %zu not the darker of the two\n", edge, unlike_darker);
      CHECK(edge > 100 && unlike_darker == 0);
      rays.objects = true;

      // 12b. The CPU's steps a frame at the game's scene draw count.
      rays.replace_maps = 0.f;
      constexpr int TILE_ROWS = 43;
      constexpr int STILL_TILES = 1654;
      constexpr int MOVING_TILES = 152;
      const float spacing_x = (ground.box_max[0] - ground.box_min[0]) / TILE_ROWS;
      const float spacing_y = (ground.box_max[1] - ground.box_min[1]) / TILE_ROWS;
      for (int index = 0; index < STILL_TILES + MOVING_TILES; ++index) {
        const float x = ground.box_min[0] + (spacing_x * static_cast<float>(index % TILE_ROWS));
        const float y = ground.box_min[1] + (spacing_y * static_cast<float>(index / TILE_ROWS));
        tiles.push_back({.box_min = {x, y, ground.box_min[2] + 100.f, 1.f},
                         .box_max = {x + (0.8f * spacing_x), y + (0.8f * spacing_y), ground.box_min[2] + 100.f, 1.f},
                         .height = ground.height + 100.0});
      }
      twattila::rt_scene::StartProfile();
      constexpr int SETTLE_FRAMES = 40;
      constexpr int BENCH_FRAMES = 60;
      int bench_traced = 0;
      int64_t answer_ticks = 0;
      for (int frame = 0; frame < SETTLE_FRAMES + BENCH_FRAMES; ++frame) {
        if (frame == SETTLE_FRAMES) {
          rays.steps = {};
          answer_ticks = twattila::dlaa_bridge::bridge.answer_ticks;
        }
        for (size_t moving = STILL_TILES; moving < tiles.size(); ++moving) {
          tiles[moving].box_min[0] += 40.f;
          tiles[moving].box_max[0] += 40.f;
        }
        if (play_frame() && frame >= SETTLE_FRAMES) ++bench_traced;
      }
      LARGE_INTEGER frequency;
      QueryPerformanceFrequency(&frequency);
      const ruse::ray_tracing::State::Steps& steps = rays.steps;
      const auto step_ms = [&](int64_t ticks) {
        return 1000.0 * static_cast<double>(ticks) / static_cast<double>(frequency.QuadPart) / static_cast<double>(std::max(steps.frames, 1u));
      };
      std::printf("CPU steps (%d still + %d moving tiles of %u triangles, %d of %d frames traced; %s): %u frames, ms a frame: frame %.2f, replay %.2f, "
                  "ground passes %.2f (D3D9 wait %.2f, capture %.2f, trace request %.2f, D3D11 and helper wait %.2f), anti-aliasing %.2f, the "
                  "helper's answers %.2f\n",
                  STILL_TILES, MOVING_TILES, GRID_INDEX_COUNT / 3, bench_traced, BENCH_FRAMES, twattila::rt_scene::Status().c_str(), steps.frames,
                  step_ms(steps.frame), step_ms(steps.replay), step_ms(steps.ground), step_ms(steps.host_wait), step_ms(steps.capture),
                  step_ms(steps.trace), step_ms(steps.proxy_wait), step_ms(steps.evaluate),
                  step_ms(twattila::dlaa_bridge::bridge.answer_ticks - answer_ticks));
      CHECK(bench_traced == BENCH_FRAMES && steps.frames >= BENCH_FRAMES - 1);
      CHECK(twattila::rt_scene::Status().find("NRD SIGMA") != std::string::npos);
      tiles.clear();

      // 12d. The s14 texel of the ground's traced bounce, the add-on's own side of it (ShadeGround). The last picture is nearly black: a
      // surface on the screen sends next to nothing back (0 would say that the picture did not show it: rt_path.hlsli LightKnown).
      // The guides as addon.cpp sets them with this row: without them the helper learns nothing.
      constexpr int NEARLY_BLACK = 2;
      int picture_level = NEARLY_BLACK;
      state.guides = true;
      main_pass = [&] {
        CHECK(SUCCEEDED(host->ColorFill(Level(scene.Get()).Get(), nullptr, D3DCOLOR_ARGB(255, picture_level, picture_level, picture_level))));
      };
      for (const uint32_t mode : {1u, 2u}) {
        rays = ruse::ray_tracing::State{};
        rays.ground = true;
        rays.bounce = true;
        rays.traced_bounce = mode;
        rays.guides = true;
        rays.proxy_queue = &proxy_queue;
        rays.toward_sun = {static_cast<float>(toward_sun[0]), static_cast<float>(toward_sun[1]), static_cast<float>(toward_sun[2])};
        rays.ambient_colour = {0.2f, 0.17f, 0.14f};  // the recorded battle's
        rays.ambient_frame = state.frame;
        // The open ground's pixels: all; those a bounce texel answered for; x as it should be; the light as it should be (one of
        // the four texels the pass picks from, with the ambient beside it where that stays); light from the bounce there.
        struct TexelCount {
          size_t ground = 0;
          size_t answered = 0;
          size_t kept_right = 0;
          size_t light_right = 0;
          size_t lit = 0;
        };
        const auto count_texels = [&](bool replaced) {
          const std::vector<uint8_t> texels = ReadHost(host, rays.ground_light.host_surface.Get(), 8);
          const std::vector<uint8_t> bounce = ReadProxy(devices, rays.traced_light.Get(), 8);
          TexelCount count;
          for (UINT y = 0; y < HEIGHT; ++y) {
            for (UINT x = 0; x < WIDTH; ++x) {
              const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
              if (expected[index] != 1) continue;
              const auto light_is = [&](const std::array<float, 3>& bounced, bool ambient_beside) {
                for (size_t channel = 0; channel < 3; ++channel) {
                  const float wanted = (ruse::ray_tracing::BOUNCE_STRENGTH * std::max(bounced[channel], 0.f))
                                       + (ambient_beside ? std::pow(rays.ambient_colour[channel], 2.2f) : 0.f);
                  if (!(std::abs(Half(texels, (index * 4) + 1 + channel) - wanted) <= 2e-4f + (0.002f * wanted))) return false;
                }
                return true;
              };
              bool answered = false;
              bool right = false;
              bool lit = false;
              for (UINT row = y; row < std::min(y + 2, HEIGHT); ++row) {
                for (UINT column = x; column < std::min(x + 2, WIDTH); ++column) {
                  const size_t texel = ((static_cast<size_t>(row) * WIDTH) + column) * 4;
                  if (!(Half(bounce, texel + 3) > 0.f)) continue;
                  const std::array<float, 3> bounced = {Half(bounce, texel), Half(bounce, texel + 1), Half(bounce, texel + 2)};
                  answered = true;
                  right = right || light_is(bounced, mode == 2 && !replaced);
                  lit = lit || bounced[1] > 0.f;
                }
              }
              if (!answered) right = light_is({}, mode == 2);
              ++count.ground;
              count.answered += answered ? 1 : 0;
              count.kept_right += (Half(texels, index * 4) == (mode == 2 ? 0.f : 1.f)) ? 1 : 0;
              count.light_right += right ? 1 : 0;
              count.lit += lit ? 1 : 0;
            }
          }
          return count;
        };
        TexelCount first;
        TexelCount last;
        bool replaced = false;
        int bounced_frames = 0;
        const ULONGLONG began = GetTickCount64();
        while (last.ground == 0 && GetTickCount64() - began < 90000) {
          if (!play_frame() || rays.bounce_frame != state.frame) {
            Sleep(1);
            continue;
          }
          ++bounced_frames;
          replaced = ruse::ray_tracing::PathsReplaceAmbient();
          if (bounced_frames == 1) first = count_texels(replaced);
          if (replaced || (mode == 1 && bounced_frames == 200)) last = count_texels(replaced);
        }
        for (const auto& [name, count] : {std::pair{"first", first}, std::pair{"last", last}}) {
          std::printf("Traced bounce %u, %s of %d frames (the ambient taken out in the end %d): open ground %zu pixels, answered %zu, x right %zu, "
                      "light right %zu, lit by the bounce %zu\n",
                      mode, name, bounced_frames, replaced ? 1 : 0, count.ground, count.answered, count.kept_right, count.light_right, count.lit);
        }
        CHECK(first.ground > 1000 * SCENE_AREA && first.kept_right * 100 >= first.ground * 99);
        CHECK(first.light_right * 100 >= first.ground * 99);
        if (mode == 2) {
          // What the helper is asked for: RTXDI's passes with the ray-traced bias correction, the sky in their reservoirs.
          namespace asked = twattila::dlaa_bridge;
          const uint32_t flags = asked::bridge.shared->rt_path_flags;
          constexpr uint32_t REUSE = asked::RT_PATH_REUSE | asked::RT_PATH_REUSE_LEAN | asked::RT_PATH_REUSE_NEAR | asked::RT_PATH_REUSE_BALANCED
                                     | asked::RT_PATH_REUSE_BALANCED_RAYTRACED;
          const bool ray_traced_reuse = (flags & (REUSE | asked::RT_PATH_SKY_APART)) == REUSE;
          std::printf("Path-Traced's reuse asked for: 0x%08X\n", flags);
          CHECK(ray_traced_reuse);
          // And what it runs, in its own log beside this exe: an older helper leaves the request's flag out.
          const std::vector<uint8_t> helper_log = ReadFile("renodx-tw-dlaa64.log");
          CHECK(std::string_view(reinterpret_cast<const char*>(helper_log.data()), helper_log.size())
                    .find("ReSTIR GI in RTXDI's passes: on, ray-traced bias correction.")
                != std::string_view::npos);
        }
        CHECK(replaced == (mode == 2) && last.ground > 1000 * SCENE_AREA && last.kept_right * 100 >= last.ground * 99);
        CHECK(last.answered * 100 >= last.ground * 99 && (mode == 1 || last.lit * 100 >= last.ground * 99));
        CHECK(last.light_right * 100 >= last.ground * 99);
      }

      // 12d's light itself, Path-Traced, against the closed form: the game's ambient, linear, x the share of the sky the ground sees.
      // `hidden` hides Lambert's form factor of its corners [Lambert 1760: 1 / (2 pi) x the sum over the edges of the angle each
      // subtends x its plane's normal . the ground's]; what lies there sends back between `sent[0]` and `sent[1]` of the ambient (a
      // surface the screen doesn't show, the plateau's underside: 0 to 1), so there the light has two ends. The bar, written before the run: 4 %, NRD's half
      // floats cut over 40 frames of history (40 x 2^-10); the median over the pixels, after 200 frames (0.6 % of an older history). One picture's
      // median is noisy (the wall's foot, three programs with the same light: 0.956 to 0.965), so it is the mean of eight pictures, a history apart, within
      // the bar + 3 of its standard errors; those stay below 0.25 %.
      const auto light_holds = [&](const char* name, const std::array<std::array<double, 3>, 4>& hidden, const std::array<double, 2>& sent, const auto& judged) {
        constexpr int SETTLED_FRAMES = 200;
        constexpr int HISTORY_FRAMES = 40;
        constexpr size_t PICTURES = 8;
        constexpr double BAR = 0.04;
        constexpr double MOST_ERROR = 0.0025;
        const ULONGLONG began = GetTickCount64();
        int settled = 0;
        std::vector<std::vector<uint8_t>> bounces;
        while (bounces.size() < PICTURES && GetTickCount64() - began < 150000) {
          if (play_frame() && rays.bounce_frame == state.frame && ruse::ray_tracing::PathsReplaceAmbient()) {
            ++settled;
            if (settled == SETTLED_FRAMES + (static_cast<int>(bounces.size()) * HISTORY_FRAMES)) bounces.push_back(ReadProxy(devices, rays.traced_light.Get(), 8));
          } else {
            Sleep(1);
          }
        }
        std::array<std::array<std::vector<double>, PICTURES>, 3> least;
        std::array<std::array<std::vector<double>, PICTURES>, 3> most;
        double hidden_sum = 0;
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            const size_t index = (static_cast<size_t>(y) * WIDTH) + x;
            const Vector point = HitGround(inverse, ground, x, y).point;
            if (!judged(index, point)) continue;
            double share = 0;
            for (size_t corner = 0; corner < 4; ++corner) {
              std::array<std::array<double, 3>, 2> ends = {hidden[corner], hidden[(corner + 1) % 4]};
              for (std::array<double, 3>& end : ends) {
                for (size_t axis = 0; axis < 3; ++axis) end[axis] -= point[axis];
              }
              const auto& [a, b] = ends;
              const double along = (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
              const double up = (a[0] * b[1]) - (a[1] * b[0]);
              const double across = std::hypot((a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), up);
              if (across > 0) share += std::atan2(across, along) * up / across;
            }
            share = std::abs(share) / (2 * std::numbers::pi);
            hidden_sum += share;
            for (size_t picture = 0; picture < bounces.size(); ++picture) {
              for (size_t channel = 0; channel < 3; ++channel) {
                const double arrived = Half(bounces[picture], (index * 4) + channel) / std::pow(rays.ambient_colour[channel], 2.2f);
                least[channel][picture].push_back(arrived / (1 - share + (share * sent[0])));
                most[channel][picture].push_back(arrived / (1 - share + (share * sent[1])));
              }
            }
          }
        }
        const size_t pixels = least[0][0].size();
        const bool whole = bounces.size() == PICTURES && pixels > SCENE_AREA;
        bool right = whole;
        std::printf("Path-Traced's light, %s: %zu pixels after %d frames, %.3f of the sky hidden on average; median arrived / wanted, the mean of %zu pictures", name,
                    pixels, settled, hidden_sum / static_cast<double>(std::max<size_t>(pixels, 1)), bounces.size());
        for (size_t channel = 0; channel < 3 && whole; ++channel) {
          // The pictures' medians: their mean and its standard error.
          const auto middle = [](std::array<std::vector<double>, PICTURES>* pictures) {
            double sum = 0;
            double squares = 0;
            for (std::vector<double>& values : *pictures) {
              const auto median = values.begin() + static_cast<ptrdiff_t>(values.size() / 2);
              std::ranges::nth_element(values, median);
              sum += *median;
              squares += *median * *median;
            }
            const double mean = sum / PICTURES;
            return std::pair{mean, std::sqrt(std::max((squares / PICTURES) - (mean * mean), 0.0) / (PICTURES - 1))};
          };
          const auto [low, low_error] = middle(&least[channel]);
          const auto [high, high_error] = middle(&most[channel]);
          std::printf(" %.4f (at most %.4f, standard error %.4f)", high, low, low_error);
          right = right && low + (3 * low_error) >= 1 - BAR && high - (3 * high_error) <= 1 + BAR && low_error <= MOST_ERROR && high_error <= MOST_ERROR;  // a NaN is wrong
        }
        std::printf("\n");
        return right;
      };
      // The open ground beside the plateau.
      const double plateau_z = plateau.height;
      const bool open_ground_right = light_holds("open ground",
                                                 {{{plateau.box_min[0], plateau.box_min[1], plateau_z},
                                                   {plateau.box_max[0], plateau.box_min[1], plateau_z},
                                                   {plateau.box_max[0], plateau.box_max[1], plateau_z},
                                                   {plateau.box_min[0], plateau.box_max[1], plateau_z}}},
                                                 {0.0, 1.0}, [&](size_t index, const Vector&) { return expected[index] == 1; });
      CHECK(open_ground_right);
      // The ambient counted once: a wall 30 m high and 40 m wide in the plateau's place, its lit side on the screen; the ground 5 to
      // 12 m before its middle (no part of the wall further than the paths' 50 m). The wall's albedo is rt_guides' UNKNOWN_ALBEDO, .35: with
      // the ambient added at it once more (run.ps1 -Fault twice) 12 to 22 % brighter.
      const double wall_x = 0.5 * (ground.box_min[0] + ground.box_max[0]);
      const double wall_y = 0.5 * (ground.box_min[1] + ground.box_max[1]);
      const double wall_top = ground.height + 3000.0;
      wall = Ground{
          .box_min = {static_cast<float>(wall_x), static_cast<float>(wall_y - 2000.0), ground.box_min[2], 1.f},
          .box_max = {static_cast<float>(wall_x), static_cast<float>(wall_y + 2000.0), static_cast<float>(wall_top), 1.f},
          .height = ground.height,
      };
      const std::array<std::array<double, 3>, 4> wall_corners = {{{wall_x, wall_y - 2000.0, ground.height},
                                                                  {wall_x, wall_y + 2000.0, ground.height},
                                                                  {wall_x, wall_y + 2000.0, wall_top},
                                                                  {wall_x, wall_y - 2000.0, wall_top}}};
      const auto wall_foot = [&](size_t, const Vector& point) {
        return point[0] > wall_x - 1200.0 && point[0] < wall_x - 500.0 && std::abs(point[1] - wall_y) < 800.0;
      };
      // First a wall the last picture holds no light of (black: as where the camera has just turned to). Its light is not known: the paths
      // light it by the half of the sky it faces at least, by the whole at most, x its albedo. Taken as known, 0, the foot is 6 to 10 %
      // under the least. Before the other letter: the helper's cache has no light of this wall yet.
      picture_level = 0;
      const bool unlit_wall_right = light_holds("before a wall without a last picture", wall_corners, {0.5 * 0.35, 0.35}, wall_foot);
      CHECK(unlit_wall_right);
      picture_level = NEARLY_BLACK;
      const bool wall_foot_right = light_holds("a wall's foot", wall_corners, {0.0, 0.0}, wall_foot);
      CHECK(wall_foot_right);
      wall.reset();
      main_pass = {};
      state.guides = false;

      // 12e. A sprite under the paths (OnSpriteDraw with the real helper; sprites.cpp has its picture): the atlas's second
      // layer drawn as each frame starts (one copy over the whole of it, one colour, one normal), a card of it before any
      // terrain draw. Once the paths have taken the ambient's place, on 99 % of the card's pixels: the s14 texel's x 0, the
      // helper's albedo and normal guides the card's (one 8-bit step; asin(sqrt(3) / 255) and the half float's).
      {
        rays = ruse::ray_tracing::State{};
        rays.ground = true;
        rays.bounce = true;
        rays.traced_bounce = 2;
        rays.guides = true;
        state.guides = true;
        rays.proxy_queue = &proxy_queue;
        rays.toward_sun = {static_cast<float>(toward_sun[0]), static_cast<float>(toward_sun[1]), static_cast<float>(toward_sun[2])};
        rays.ambient_colour = {0.2f, 0.17f, 0.14f};
        rays.ambient_frame = state.frame;
        GameList sprite_list;
        sprite_list.owner = &host_device;
        constexpr float ATLAS = 2048.f;
        constexpr std::array<uint8_t, 3> ALBEDO = {102, 140, 64};
        constexpr std::array<float, 3> NORMAL = {0.6f, 0.f, 0.8f};
        const auto listed = [](std::span<const ruse::ray_tracing::PatchedShader> table, uint32_t hash) {
          const auto found = std::ranges::find(table, hash, &ruse::ray_tracing::PatchedShader::hash);
          REQUIRE(found != table.end());
          return reinterpret_cast<const DWORD*>(found->code.data());
        };
        ComPtr<IDirect3DVertexShader9> copy_vs;
        ComPtr<IDirect3DPixelShader9> copy_ps;
        ComPtr<IDirect3DVertexShader9> card_vs;
        ComPtr<IDirect3DPixelShader9> card_ps;
        const std::vector<uint8_t> card_code = ReadFile(std::string(argv[1]) + R"(\0x3232ADF9.vs_3_0.cso)");
        REQUIRE(!card_code.empty() && SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(card_code.data()), card_vs.GetAddressOf()))
                && SUCCEEDED(host->CreateVertexShader(listed(ruse::ray_tracing::UNIT_NORMAL_SHADERS, 0xCFCD91F6), copy_vs.GetAddressOf()))
                && SUCCEEDED(host->CreatePixelShader(listed(ruse::ray_tracing::SPRITE_ATLAS_SHADERS, 0xA5F4F8C5), copy_ps.GetAddressOf()))
                && SUCCEEDED(host->CreatePixelShader(listed(ruse::ray_tracing::SPRITE_LIGHT_SHADERS, 0x160B4220), card_ps.GetAddressOf())));
        // One vertex for both: position, normal (the card: its corner), the tile (the card: the atlas's place and size), the texel.
        struct SpriteVertex {
          std::array<float, 3> position;
          std::array<float, 4> normal;
          std::array<float, 4> tile;
          std::array<float, 2> texel;
        };
        constexpr std::array<D3DVERTEXELEMENT9, 7> SPRITE_LAYOUT = {{
            {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
            {0, 12, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
            {0, 12, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 1},
            {0, 28, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
            {0, 28, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
            {0, 44, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
            D3DDECL_END(),
        }};
        ComPtr<IDirect3DVertexDeclaration9> sprite_layout;
        REQUIRE(SUCCEEDED(host->CreateVertexDeclaration(SPRITE_LAYOUT.data(), sprite_layout.GetAddressOf())));
        ComPtr<IDirect3DSurface9> atlas_surface;
        REQUIRE(SUCCEEDED(host->CreateRenderTarget(3840, 2160, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, atlas_surface.GetAddressOf(), nullptr)));
        const ComPtr<IDirect3DTexture9> leaf = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, 1, 1);
        const ComPtr<IDirect3DTexture9> sprites = MakeTarget(host, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, static_cast<UINT>(ATLAS), static_cast<UINT>(ATLAS));
        // The game's lit atlas: opaque, a bit over its ambient (its alpha 1 - coverage).
        REQUIRE(leaf != nullptr && sprites != nullptr
                && SUCCEEDED(host->ColorFill(Level(leaf.Get()).Get(), nullptr, D3DCOLOR_ARGB(255, ALBEDO[0], ALBEDO[1], ALBEDO[2])))
                && SUCCEEDED(host->ColorFill(Level(sprites.Get()).Get(), nullptr, D3DCOLOR_ARGB(0, 40, 45, 20))));
        const auto bind_target = [&](IDirect3DSurface9* target, float width, float height) {
          if (const auto handle = reinterpret_cast<uint64_t>(target); handle != state.render_target) {
            ruse::ray_tracing::CloseSpriteLayers(host);
            bridge::NoteTargets(handle, state.depth_stencil);
          }
          host->SetRenderTarget(0, target);
          const D3DVIEWPORT9 viewport = {.X = 0, .Y = 0, .Width = static_cast<DWORD>(width), .Height = static_cast<DWORD>(height), .MinZ = 0.f, .MaxZ = 1.f};
          host->SetViewport(&viewport);
          bridge::NoteViewport(0.f, 0.f, width, height);
        };
        const auto draw_sprite = [&](std::span<const float> vertex_constants, const std::array<SpriteVertex, 4>& corners) {
          host->SetVertexShaderConstantF(0, vertex_constants.data(), static_cast<UINT>(vertex_constants.size() / 4));
          bridge::OnPushConstants(2, 0, static_cast<uint32_t>(vertex_constants.size()), vertex_constants.data());
          constexpr std::array<float, 8> PIXEL_CONSTANTS = {1.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
          host->SetPixelShaderConstantF(0, PIXEL_CONSTANTS.data(), 2);
          const std::array<float, 4> texel_size = {1.f / WIDTH, 1.f / HEIGHT, 0.5f / WIDTH, 0.5f / HEIGHT};
          host->SetPixelShaderConstantF(210, texel_size.data(), 1);
          host->SetVertexDeclaration(sprite_layout.Get());
          host->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
          host->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
          host->BeginScene();
          ruse::ray_tracing::BindUntraced(host);
          ruse::ray_tracing::OnGuideDraw(&sprite_list);
          ruse::ray_tracing::OnSpriteDraw(&sprite_list);
          host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, corners.data(), sizeof(SpriteVertex));
          host->EndScene();
        };
        frame_start = [&] {
          host->SetDepthStencilSurface(nullptr);
          bind_target(atlas_surface.Get(), ATLAS, ATLAS);
          host->SetVertexShader(copy_vs.Get());
          host->SetPixelShader(copy_ps.Get());
          sprite_list.Bind(0xCFCD91F6, 0xA5F4F8C5);
          for (DWORD index = 0; index < 3; ++index) host->SetTexture(index, leaf.Get());
          // The atlas's camera: the world's x right, y up, z toward the viewer; no turn, no sun view; the recorded ambient.
          constexpr std::array<float, 19 * 4> CONSTANTS = {
              2.f / ATLAS, 0, 0, -1.f, 0, 2.f / ATLAS, 0, -1.f, 0, 0, -0.1f, 0.5f, 0, 0, 0, 1,
              1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0,
              1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0,
              0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
              1, 1, 1, 1, 0.8365f, 0.2241f, -0.5f, 0, 0.1105f, -0.0349f, -0.9933f, 0,
              0.2f, 0.17f, 0.14f, 1, 0.25f, 0.1975f, 0.1451f, 1, 0, 0.0667f, 0.1f, 1,
          };
          std::array<SpriteVertex, 4> corners = {};
          for (size_t corner = 0; corner < 4; ++corner) {
            corners[corner] = {
                .position = {static_cast<float>(corner & 1) * ATLAS, static_cast<float>(corner >> 1) * ATLAS, 0.f},
                .normal = {(0.5f * NORMAL[0]) + 0.5f, (0.5f * NORMAL[1]) + 0.5f, (0.5f * NORMAL[2]) + 0.5f, 0.f},
                .tile = {0.f, 0.f, 1.f, 1.f},
                .texel = {0.5f, 0.5f},
            };
          }
          draw_sprite(CONSTANTS, corners);
        };
        // The card lies flat, 3 m over the ground's rim.
        const float side_x = ground.box_max[0] - ground.box_min[0];
        const float side_y = ground.box_max[1] - ground.box_min[1];
        const Ground card = {
            .box_min = {ground.box_min[0] + (0.04f * side_x), ground.box_min[1] + (0.3f * side_y), ground.box_min[2] + 300.f, 1.f},
            .box_max = {ground.box_min[0] + (0.21f * side_x), ground.box_min[1] + (0.7f * side_y), ground.box_min[2] + 300.f, 1.f},
            .height = ground.height + 300.0,
        };
        main_pass = [&] {
          bind_target(Level(scene.Get()).Get(), static_cast<float>(WIDTH), static_cast<float>(HEIGHT));
          host->SetDepthStencilSurface(depth_surface.Get());
          host->SetRenderState(D3DRS_ZENABLE, TRUE);
          host->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
          host->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
          host->SetVertexShader(card_vs.Get());
          host->SetPixelShader(card_ps.Get());
          sprite_list.Bind(0x3232ADF9, 0x160B4220);
          state.pixel_texture_0 = reinterpret_cast<uint64_t>(sprites.Get());
          for (DWORD index = 0; index < 3; ++index) {
            host->SetTexture(index, sprites.Get());
            host->SetSamplerState(index, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
            host->SetSamplerState(index, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
          }
          std::array<float, 12 * 4> constants = {};
          std::ranges::copy(drawn, constants.begin());
          constants[(7 * 4) + 3] = 1.f;
          std::fill_n(constants.begin() + (8 * 4), 3, 1.f);
          const Vector eye = Unproject(inverse, 0, 0, 0);
          for (size_t axis = 0; axis < 3; ++axis) constants[(10 * 4) + axis] = static_cast<float>(eye[axis]);
          constants[11 * 4] = 1.f;  // no haze
          std::array<SpriteVertex, 4> corners = {};
          for (size_t corner = 0; corner < 4; ++corner) {
            const bool right = (corner & 1) != 0;
            const bool down = corner > 1;
            corners[corner] = {
                .position = {(right ? card.box_max : card.box_min)[0], (down ? card.box_max : card.box_min)[1], card.box_min[2]},
                .normal = {0.f, 0.f, (right ? 1.f : 0.f), (down ? 1.f : 0.f)},
                .tile = {1.f / 512.f, 1.f / 512.f, 1.f, 1.f},
            };
          }
          draw_sprite(constants, corners);
          state.pixel_texture_0 = reinterpret_cast<uint64_t>(scene.Get());
        };
        const ULONGLONG began = GetTickCount64();
        int after = 0;
        while (after < 10 && GetTickCount64() - began < 120000) {
          if (!play_frame() || rays.bounce_frame != state.frame) {
            Sleep(1);
          } else if (ruse::ray_tracing::PathsReplaceAmbient() && rays.gathered_frame == state.frame) {
            ++after;
          }
        }
        REQUIRE(after == 10);
        const auto& helper = twattila::dlaa_bridge::bridge;
        const std::vector<uint8_t> texels = ReadHost(host, rays.ground_light.host_surface.Get(), 8);
        const std::vector<uint8_t> albedo = ReadProxy(devices, helper.diffuse_albedo.texture.Get(), 4);
        const std::vector<uint8_t> normals = ReadProxy(devices, helper.normals.texture.Get(), 8);
        D3D11_TEXTURE2D_DESC guide_desc = {};
        helper.normals.texture->GetDesc(&guide_desc);
        size_t pixels = 0;
        size_t taken_out = 0;
        size_t albedo_right = 0;
        size_t normal_right = 0;
        for (UINT y = 0; y < HEIGHT; ++y) {
          for (UINT x = 0; x < WIDTH; ++x) {
            if (HitGround(inverse, card, x, y).inside < 0.05 || HitGround(inverse, plateau, x, y).inside > -0.02) continue;
            ++pixels;
            taken_out += (Half(texels, ((static_cast<size_t>(y) * WIDTH) + x) * 4) == 0.f) ? 1 : 0;
            const size_t texel = ((static_cast<size_t>(y) * guide_desc.Width) + x) * 4;
            bool right = true;
            double along = 0;
            for (size_t channel = 0; channel < 3; ++channel) {
              right = right && std::abs(albedo[texel + channel] - (255.0 * std::pow(ALBEDO[channel] / 255.0, 2.2))) <= 1.0;
              along += static_cast<double>(Half(normals, texel + channel)) * NORMAL[channel];
            }
            albedo_right += right ? 1 : 0;
            normal_right += (std::acos(std::clamp(along, -1.0, 1.0)) <= std::asin(std::sqrt(3.0) / 255.0) + 1e-3) ? 1 : 0;
          }
        }
        std::printf("A sprite under the paths: %zu pixels, the ambient out of %zu, albedo right %zu, normal right %zu\n", pixels, taken_out, albedo_right, normal_right);
        CHECK(pixels > 100 * SCENE_AREA && taken_out * 100 >= pixels * 99);
        CHECK(albedo_right * 100 >= pixels * 99 && normal_right * 100 >= pixels * 99);
        frame_start = {};
        main_pass = {};
        state.guides = false;
        ruse::ray_tracing::CloseSpriteLayers(host);
        ruse::ray_tracing::BindGuides(host, false);
      }
      rays = ruse::ray_tracing::State{};
      replay.enabled = false;
      replay.rays = false;
      replay.recording = true;
      replay.previous.clear();
      replay.draws.clear();
      replay.constants.clear();
      state.ray_tracing = false;
      twattila::rt_scene::Update({});

      // 12c. What the rays' scene takes of the game's draws: only solid ones, each with its camera rows (c192 after a skinned
      // draw's bones, c4, c0) moved into this frame's camera and every other constant the game's; a rigid draw keeps its
      // place when only constants its position doesn't read change (0x134D3279: the sun's matrix in c0-c3).
      {
        const Matrix last_camera = {1.2, 0, 0, 3, 0, 1.9, 0, -2, 0, 0, 1.0001, -1, 0, 0, 1, 40};
        const double turn = 0.035;
        const Matrix this_camera = Multiply(last_camera, {std::cos(turn), 0, std::sin(turn), 1.5, 0, 1, 0, -0.75, -std::sin(turn), 0, std::cos(turn), 2, 0, 0, 0, 1});
        const std::array<float, 16> last_inverse = ToFloat(Inverse(last_camera));
        const Matrix model = {0.8, -0.6, 0, 12, 0.6, 0.8, 0, -7, 0, 0, 1, 5, 0, 0, 0, 1};
        const std::array<float, 16> drawn_rows = ToFloat(Multiply(last_camera, model));
        const Matrix wanted_rows = Multiply(this_camera, model);
        constexpr uint64_t SKINNED_DECLARATION = 0xDEC2;
        constexpr uint64_t SKINNED_VERTICES = 0xB0F5;
        const std::array<reshade::api::input_element, 2> skinned_elements = {{
            {.semantic = "POSITION", .semantic_index = 0, .format = reshade::api::format::r32g32b32_float},
            {.semantic = "BLENDINDICES", .semantic_index = 0, .format = reshade::api::format::r8g8b8a8_uint, .offset = 12},
        }};
        const reshade::api::pipeline_subobject skinned_input = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = 2,
                                                                .data = const_cast<reshade::api::input_element*>(skinned_elements.data())};
        ruse::replay::OnInitPipeline(&game_device, {}, 1, &skinned_input, {SKINNED_DECLARATION});
        mirror(SKINNED_VERTICES, std::vector<uint8_t>(4 * 16));
        rays = ruse::ray_tracing::State{};
        replay.enabled = true;
        replay.rays = true;
        replay.streams = {SKINNED_VERTICES};
        replay.offsets = {};
        replay.strides = {16};
        replay.index_buffer = INDICES;
        replay.index_offset = 0;
        replay.index_size = 2;
        const auto shader_of = [](uint32_t hash) {
          const auto found = std::ranges::lower_bound(ruse::replay::SHADERS, hash, {}, &ruse::replay::ReplayShader::hash);
          return (found != ruse::replay::SHADERS.end() && found->hash == hash) ? &*found : nullptr;
        };
        using reshade::api::dynamic_state;
        const auto set_states = [&](std::array<uint32_t, 5> values) {
          constexpr std::array<dynamic_state, 5> STATES = {dynamic_state::primitive_topology, dynamic_state::blend_enable, dynamic_state::depth_enable,
                                                           dynamic_state::depth_write_mask, dynamic_state::render_target_write_mask};
          ruse::replay::OnBindPipelineStates(&command_list, STATES.size(), STATES.data(), values.data());
        };
        constexpr uint32_t TRIANGLES = static_cast<uint32_t>(reshade::api::primitive_topology::triangle_list);
        constexpr std::array<uint32_t, 5> SOLID = {TRIANGLES, 0, 1, 1, 0xF};
        for (const auto [hash, camera] : {std::pair{0x1992D6A0u, 192}, std::pair{0x134D3279u, 4}, std::pair{0x0C9E1A84u, 0}}) {
          const ruse::replay::ReplayShader* shader = shader_of(hash);
          REQUIRE(shader != nullptr);
          replay.declaration = (camera == 192) ? SKINNED_DECLARATION : DECLARATION;
          std::array<float, 1024> constants = {};
          for (size_t index = 0; index < constants.size(); ++index) constants[index] = 0.25f + (0.001f * static_cast<float>(index));
          std::ranges::copy(drawn_rows, constants.begin() + (camera * 4));
          for (int frame = 0; frame < 2; ++frame) {
            if (camera == 4) constants[1] += 0.125f;  // the sun's matrix changes from frame to frame
            bridge::OnPushConstants(2, 0, static_cast<uint32_t>(constants.size()), constants.data());
            // Blended, not depth-tested, not depth-written, no colour: none of them recorded; then the solid one.
            for (const std::array<uint32_t, 5>& states : {std::array<uint32_t, 5>{TRIANGLES, 1, 1, 1, 0xF}, {TRIANGLES, 0, 0, 1, 0xF}, {TRIANGLES, 0, 1, 0, 0xF},
                                                          {TRIANGLES, 0, 1, 1, 0}}) {
              set_states(states);
              ruse::replay::Record(shader, 0u, 6, 0, 0);
              CHECK(replay.draws.empty());
            }
            set_states(SOLID);
            ruse::replay::Record(shader, 0u, 6, 0, 0);
            CHECK(replay.draws.size() == 1 && replay.counts.see_through == 4);
            ruse::replay::Replay(last_inverse);
          }
          CHECK(replay.previous.size() == 1 && replay.previous[0].placed == (camera != 192));
          std::array<double, 16> now = {};
          std::ranges::copy(this_camera, now.begin());
          ruse::replay::CaptureScene(&proxy_list, now);
          D3D11_BUFFER_DESC desc = {};
          replay.game_constants->GetDesc(&desc);
          desc.Usage = D3D11_USAGE_STAGING;
          desc.BindFlags = 0;
          desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
          ComPtr<ID3D11Buffer> staging;
          REQUIRE(SUCCEEDED(devices.proxy->CreateBuffer(&desc, nullptr, staging.GetAddressOf())));
          devices.context->CopyResource(staging.Get(), replay.game_constants.Get());
          D3D11_MAPPED_SUBRESOURCE mapped = {};
          REQUIRE(SUCCEEDED(devices.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
          std::array<float, 1024> captured = {};
          std::memcpy(captured.data(), mapped.pData, sizeof(captured));
          devices.context->Unmap(staging.Get(), 0);
          double worst_row = 0;
          size_t changed = 0;
          for (int row = 0; row < 4; ++row) {
            double length = 0;
            for (int column = 0; column < 4; ++column) length = std::max(length, std::abs(wanted_rows[(row * 4) + column]));
            for (int column = 0; column < 4; ++column) {
              worst_row = std::max(worst_row, std::abs(captured[((camera + row) * 4) + column] - wanted_rows[(row * 4) + column]) / length);
            }
          }
          for (size_t index = 0; index < shader->registers * 4u; ++index) {
            if (index / 4 >= static_cast<size_t>(camera) && index / 4 < static_cast<size_t>(camera) + 4) continue;
            if (captured[index] != constants[index]) ++changed;
          }
          std::printf("Rays' scene, 0x%08X (camera at c%d): its rows in this frame's camera off by %.1e, %zu other constants changed\n", hash, camera,
                      worst_row, changed);
          CHECK(worst_row < 1e-5 && changed == 0);
        }
        rays = ruse::ray_tracing::State{};
        replay.enabled = false;
        replay.rays = false;
        replay.previous.clear();
      }
    }
    state = bridge::State{};
    twattila::dlaa_bridge::Shutdown();
  }

  renodx::utils::device_proxy::proxy_device_reshade = nullptr;
  std::printf(failures == 0 ? "PASS\n" : "%d FAILURES\n", failures);
  return failures == 0 ? 0 : 1;
}
