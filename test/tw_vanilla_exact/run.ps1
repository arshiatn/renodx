# R13 (hdr-review-rules.md, "Vanilla exact first"): every replaced tone mapper, hdr_to_screen, bloom and lens flare's
# Vanilla path against the game's own bytes on the GPU at 3840 x 2160 (tests.cpp, one driver for every game; the table below
# names each game's shaders). The game's bytes stay out of the repository: -Dumps (the cmd_Decompiler pack and in-game dumps) and
# -Divinity1 / -Divinity2 (their shader dumps), only read. Each add-on shader is compiled here with the build's flags, its reflection
# kept (the test binds by name; the code is the same as /Qstrip_reflect's). -Games: a subset of the table's keys (A,B).
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\.
# -NoMutants: skip the constant mutants' report. -Dump <part of a name>: that shader's worst texels. -Architecture: the
# test exe's (x86: the 32-bit games' add-ons' architecture).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket).
# -NoLock: the caller holds the GPU lock. -BuildOnly / -RunOnly: one half (a build slot is not held while the run waits for its ticket).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64',
      [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
      [string]$Divinity1 = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\divinity1\census\cso'),
      [string]$Divinity2 = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\divinity2\shader_dump\dxbc'),
      [string]$Games = '', [string]$Fxc = '', [string]$OutDir = '', [switch]$NoMutants, [string]$Dump = '',
      [string]$Lock = '', [switch]$NoLock, [switch]$BuildOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_vanilla_exact'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_vanilla_exact_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$manifestPath = Join-Path $testBuild 'manifest.tsv'

if (-not $RunOnly) {
if (-not $Fxc) {
  $cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
           Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
  if (-not $cache) { throw 'No build\CMakeCache.txt: name fxc with -Fxc' }
  $Fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
}

# Each game: its add-on folder, the dump with the game's csos (0x<CRC32>.<target>.cso; another target of the same hash
# where the add-on's build differs), the shaders (by file name); Settings: shader_injection members on top of the test's
# Vanilla ones; ShaderSettings (by shader name): more of them for those shaders; Registers (by shader name): constants
# where the game's bytes carry no names (tests.cpp, GameConstants); FrameGamma: the frame's gamma whose 2.2 decode Gamma
# Correction gives in every Rendering Mode (tests.cpp's Gamma Correction check), none for NoGamma's shaders; Modes: those
# Rendering Modes where not 0 - 3; Binds: the add-on's own inputs bound (tests.cpp MakeBinds: t<slot>=<value> a switch,
# t<add-on slot>>t<game slot> read in place of the game's input, which the game then reads); Inputs (by shader name): a
# pixel shader's interpolants at given values (tests.cpp VertexShaderFor: "TEXCOORD2=x,y,z,w;..."); Textures (by shader
# name): textures by their name one value everywhere, the game's and the add-on's ("t_point_light_shadow_map=1;..."), a
# buffer its list of values repeated ("t_focal_depth=0.5,0.25,...");
# Target 'float': the game's target is a float one (the scene colour), so tests.cpp's Compare gives the game's values
# past 0 - 1 no 8-bit clamp (default: an 8-bit target, which holds them clamped); WarpGate (by shader name):
# driver-class shaders, exact on WARP at 4K only (ATN's one rule, 12-04: WARP their gate, a GPU's FAIL INFO with its
# smoke bars, tests.cpp); StockBloom (by shader name): tone mappers that read the bloom with the game's own tap in
# Rendering Mode SDR, and the high passes that make it with the game's own tap there: EXACT or FAIL, never "accepted"; OwnAlpha (by
# shader name): outputs whose alpha the add-on uses for itself and nothing shows (Attila's hdr_to_screen: frame generation's HUD
# layer): the colours alone are compared.
# $screen: tests.cpp's WIDTH x HEIGHT (tw_tiles.hpp's 3840 x 2160) as a constant (size, 1 / size) for the registers (Ryse's
# post: 0.5 / size, its PS_ScreenSize.zw).
$screen = '3840,2160,0.00026041668,0.00046296296'
# Attila and Thrones (the same table): every replaced shader the generic inputs exercise; ssr02-07 have tw_thrones_ssr,
# vfx and battlefog tw_attila_builds, dof tw_dof_blurs; the point lights and UI sprites with their own inputs: AttilaPS.
# Left out: grass00 / grass01 (their stream output is not made here: no comparable output). The videos (cutscene00) are
# made for a 2.2 screen: Gamma Correction on shows the game's bytes (off re-encodes them for the 2.0 decode), so no Gamma
# Correction check either.
$attilaShaders = @{
  FrameGamma = '2'; Settings = 'ssr_quality=1,effects_share=1,grass_height_distance=1,sky_smooth_strength=1'
  ShaderSettings = @{ '^cutscenes?\d+_' = 'gamma_correction=1' }; NoGamma = '^cutscenes?\d+_'
}
$table = [ordered]@{
  'Shogun2'     = @{ Folder = 'twshogun2completeedition'; Dump = 'dump_shader_shogun2_pack\cso'; Shaders = '^(tonemap|flare|hdrflare)\d+_' }
  # Shogun 2's other replaced pixel shaders (skill audit 11-16: every replacement against the game's bytes), those exact
  # with their control caught. highlight00 / ssrcopy00 (render scale: read at the pixel, the game at its quad's texcoord)
  # with that texcoord the screen's uv and screen-size textures, as the game's quad at 100% (screen_uv); ribbon00 (the
  # viewport from the camera, the game's from g_viewport_offset_scale: the whole screen at 100%, tests.cpp's
  # GameConstants; its scene depth one value (Textures) and inv_projection the identity (Registers): at 3840 x 2160 the
  # two formulas' screen uv part in the last bits, which picked depth texels one apart and moved the noise matrix's
  # view depth across the particle's, 1.4 % of the values discarded on one side only; its particle's view depth (TEXCOORD3.z
  # 0.2) in front of that 0.5: the generated one put it behind, every pixel discarded). pointlight00 / 01 with their light's
  # colour and a reach past every texel (point_light_PS c1: noise put
  # every texel out of reach, a black output the output-swap control can't see). sunlight00-03 (the four sun light draws;
  # the rays' t40 / t41 / t50 / t51 unbound, as without rays) with Foliage Sun Glints at the game's 1. particlelight00 and
  # vfxglow00 with their particle's depth in front of the scene's (Inputs: the generated TEXCOORDs put every particle
  # behind it, nearly every pixel discarded, the control missed on 11-16): particlelight00's clip-space TEXCOORD2 at z 0
  # and its light's reach (TEXCOORD0.x) past every texel, vfxglow00's view depth (TEXCOORD3.z) far in front, its blend
  # weight (.w) 0.5 and an ambient lift (TEXCOORD4.w -0.5: the lit colour away from 0), the campaign shroud off in both
  # (noise turned it on: an unbound shroud texture discards every pixel). Not here: treevelocity00-03 (by
  # design: the previous position divided by its w, the game's read with w = 1).
  'Shogun2PS'   = @{ Folder = 'twshogun2completeedition'; Dump = 'dump_shader_shogun2_pack\cso'
                     Shaders = '^(fog|vignette|video|uiresolve|uifigure|sun|sunlight|projectiletrail|glowmesh|vfxoverlay|dissolve|campaignwater|highlight|ssrcopy|ribbon|pointlight)\d+_|^(vfxglow0[01]|particlelight00)_'
                     ShaderSettings = @{ '^(highlight|ssrcopy)\d+_' = 'screen_uv=1'; '^sunlight\d+_' = 'foliage_glints=1' }
                     Registers = @{ '^pointlight\d+_' = 'point_light_PS[1]=0.9,0.5,0.2,1000000'; '^(particlelight00|vfxglow00)_' = 'shroud_PS[0]=0,0,0,0'
                                    '^ribbon00_' = 'camera_VS_PS[26]=1,0,0,0;camera_VS_PS[27]=0,1,0,0;camera_VS_PS[28]=0,0,1,0;camera_VS_PS[29]=0,0,0,1' }
                     Inputs = @{ '^particlelight00_' = 'TEXCOORD0=1000000,0.5,0.5,1;TEXCOORD2=0.3,0.6,0,1'; '^vfxglow00_' = 'TEXCOORD3=0.3,0.6,-1000000,0.5;TEXCOORD4=0.5,0.3,4,-0.5'
                                 '^ribbon00_' = 'TEXCOORD3=0.3,0.6,0.2,1' }
                     Textures = @{ '^ribbon00_' = 'gbuffer_readable_depth_texture=0.5' } }
  # Shogun 2's depth of field circle of confusion (R-775: compute, tests.cpp DrawCompute), dofcoc00 (bokeh hotspots) and
  # dofcoc01, Heat Haze at the game's 1 (Rendering Mode SDR) and render scale 100 %: their four images (the coc's
  # foreground / background, the foreground / background colour), the hotspots' count (u6) and the appended hotspots
  # (u5, sorted: the threads append in any order; their count printed, > 0 required), every texel's scene read through
  # the heat haze's offsets (t_distortion_srv, noise: 2 - 36 pixels). inv_projection the identity (the view depth =
  # t_depth, 0.1 - 0.9), no tilt shift, the focal info (u0: depth, width, near, near max, far, far max) 0.5 / 0.25 /
  # 0.35 / 0.15 / 0.6 / 0.85: foreground, in focus and background all drawn. dofcoc00's hotspots: the low-res image 0.5,
  # the threshold 1.4 and the sprite radius 4 pick the brightest texels (12-10: 368,677 at 4K; the noise's threshold gave
  # 6 million, past the append buffer's room). Bars (12-07, before data): the table's own, unchanged: EXACT (TOLERANCE,
  # or a few texels within 1 / 255), the control caught, A / A 0. The offsets' sum differs from the game's (TV 12-04,
  # decompile 110-112: the game's (offset x size) x 0.01 + pixel, a mad then trunc; ours offset x 0.01 x Heat Haze x
  # size x render scale + pixel): where its rounding crosses a whole pixel the scene is read one pixel over; a FAIL gets
  # that cause.
  'Shogun2CS'   = @{ Folder = 'twshogun2completeedition'; Dump = 'dump_shader_shogun2_pack\cso'; Shaders = '^dofcoc0[01]_'; Target = 'float'
                     Registers = @{ '^dofcoc' = 'camera_VS_PS[26]=1,0,0,0;camera_VS_PS[27]=0,1,0,0;camera_VS_PS[28]=0,0,1,0;camera_VS_PS[29]=0,0,0,1;Depth_of_field_cb[1]=4,1.4,0,0;Depth_of_field_cb[3]=0,0,0,0' }
                     Textures = @{ '^dofcoc' = 't_image_lowres=0.5;t_focal_depth=0.5,0.25,0.35,0.15,0.6,0.85' } }
  'Attila'      = $attilaShaders + @{ Folder = 'twattila'; Dump = 'dump_shader_twattila_pack\cso'; StockBloom = '^(t0[09]|bloom0[01])_'; OwnAlpha = '^t0[1-8]_'
                                      Shaders = '^((t|bloom|lensflare|sky|markersbattle|cutscene|vignette|autoexposure|ssao)\d+|ssr0[01]|grass02)_' }
  # Attila's per-input cases (g10_ 11-22), none in the tone mapper's place (no Gamma Correction check), all EXACT: the
  # point lights with their light's colour (POSITION1) and a reach past every texel (POSITION2.w: the generated inputs lit
  # none), the UI sprites with their clip rectangle (TEXCOORD2: left, top, right, bottom) around the whole screen, uiMap02
  # (vertex colour made for a 2.2 screen) with Gamma Correction on. The point lights' shadow builds (12 / 13 / 20 / 21 /
  # 28 / 29 / 36 / 37) with their shadow map at 1 everywhere (Textures, R-622: the generated one left 1e-4 of the light,
  # their control not caught; their WARP proof: tools/tw/testbin/g4_point_shadows); grass00 / 01 not comparable here
  # (stream output), kept as the reminder.
  'AttilaPS'    = @{ Folder = 'twattila'; Dump = 'dump_shader_twattila_pack\cso'; Settings = $attilaShaders.Settings
                     Shaders = '^(pointlight\d+|uiMap0[02]|uiMenuText00)_'; ShaderSettings = @{ '^uiMap02_' = 'gamma_correction=1' }
                     Inputs = @{ '^pointlight\d+_' = 'POSITION1=0.9,0.5,0.2,1;POSITION2=0.5,0.5,0.5,1000000'; '^ui' = 'TEXCOORD2=-1000000,1000000,1000000,-1000000' }
                     Textures = @{ '^pointlight\d+_' = 't_point_light_shadow_map=1' } }
  # Rome II (fix round 11-16): the tone mappers, bloom and lens flares and each family this driver sees, its VFX rows at 1.
  # Left out: the point lights (drawn only with the rays: tools/tw/rome2/lights_r3 on the game's bytes); bloodsplash00 (its
  # cso in no dump); dof01 / dof02 (compute, UAV output: nothing to compare); morefire00 (x 0.2 at VFX Fire Brightness 1 in
  # every mode, ATN's look since 09-30: 0.75 off); burning, explosion, smokefromarrow, snowflakes, torches, ui00,
  # historicalbattlemap00, ssao01 (EXACT, but the output-swap control isn't seen with these inputs: no proof; ssao01's own:
  # test/tw_rome2_shaders part 3). The video (video00) is made for a 2.2 screen, as Attila's cutscenes: Gamma Correction on,
  # no Gamma Correction check.
  'RomeII'      = @{ Folder = 'twrome2'; Dump = 'dump_shader_twrome2_pack\cso'; FrameGamma = '2'
                     Shaders = '^(t|bloom|lensflare|artillaryfire|artillarysmoke|autoexposure|battlefog|cloudunits|dof0[0345]|explosionsmoke|firearrow|highlightindicator|normalarrow|pagetouch|rain|sandstorm|sky|video|vignette|waterreflection)\d+v?\d*_'
                     Settings = 'vfxfirebrightness=1,vfxbloodsplash=1,vfxrain=1,vfxsnow=1,vfxfogbrightness=1,sky_smooth_strength=1,ssr_quality=1'
                     ShaderSettings = @{ '^video\d+_' = 'gamma_correction=1' }; NoGamma = '^video\d+_'
                     WarpGate = '^(t13|waterreflection00)_' }
  'Thrones'     = $attilaShaders + @{ Folder = 'twthronesofbritannia'; Dump = 'dump_shader_twthronesofbritannia_pack\cso'
                                      Shaders = '^((t|bloom|lensflare|sky|markersbattle|cutscenes|vignette|autoexposure|ssao)\d+|ssr0[01]|grass02)_' }
  # Warhammer I / II: also the sky and the vignette (WH2: the legacy battle fog 04 - 06); their other shaders in
  # test/tw_warhammer_shaders and test/tw_dof_blurs; the point lights, cinematic00 and WH2's sharpening with their own
  # inputs: WH1PS / WH2PS. Not here: WH2's cinematic01 (0.034 off by design: the video decoded as sRGB and encoded at 2.2).
  'WH1'         = @{ Folder = 'twwarhammer'; Dump = 'dump_shader_twwarhammer_pack\cso'; Shaders = '^(t|bloom|lensflare|sky|vignette)\d+_'
                     FrameGamma = '2' }
  'WH2'         = @{ Folder = 'twwarhammer2'; Dump = 'dump_shader_twwarhammer2_pack\cso'; Shaders = '^(t|bloom|lensflare|sky|vignette)\d+_|^battlefog0[4-6]_'
                     FrameGamma = '2'; Modes = '0,1,2,3,4' }
  # Their per-input cases (g10_ 11-22), none in the tone mapper's place (no Gamma Correction check), all EXACT: the point
  # lights with their light's colour (POSITION1) and a reach past every texel (POSITION2.w); WH2's pointlight00 (R-477)
  # with that colour x 100: its output is linear in it and tiny at 0.9 / 0.5 / 0.2 (its diffuse x 7.6e-5, the
  # specular left of it under ~0.003; runs 1, probe3 / 4: the control's red / green swap 0.0013 off, under 1 / 255, not
  # caught), x 100 under ~0.3, the 8-bit clamp untouched. Bars (before data): EXACT and the control caught under the
  # unchanged rules; cinematic00 with Gamma Correction on (the video made for a 2.2 screen: then the game's bytes, as
  # Attila's cutscenes), WH2's at the game's g_gamma_output 2.2 (its pow(1 / gamma) the frame's 2.2 encode), its mask off
  # (sprite_PS c3.z 0) and the clip rectangle (TEXCOORD2) around the whole screen; WH2's sharpening.
  'WH1PS'       = @{ Folder = 'twwarhammer'; Dump = 'dump_shader_twwarhammer_pack\cso'; Shaders = '^(cinematic00|pointlight0[01])_'
                     ShaderSettings = @{ '^cinematic' = 'gamma_correction=1' }
                     Inputs = @{ '^pointlight' = 'POSITION1=0.9,0.5,0.2,1;POSITION2=0.5,0.5,0.5,1000000' } }
  'WH2PS'       = @{ Folder = 'twwarhammer2'; Dump = 'dump_shader_twwarhammer2_pack\cso'; Shaders = '^(cinematic00|sharpening00|pointlight00)_'
                     ShaderSettings = @{ '^cinematic' = 'gamma_correction=1' }
                     Registers = @{ '^cinematic' = 'colorimetry_VS_PS[0]=1,2.2,0.45454547,0;sprite_PS[3]=0,0,0,0' }
                     Inputs = @{ '^pointlight' = 'POSITION1=90,50,20,1;POSITION2=0.5,0.5,0.5,1000000'; '^cinematic' = 'TEXCOORD2=-1000000,1000000,1000000,-1000000' } }
  # WH2's FXAA on the clipped scene ramp at alpha 1 (t0~sdr: the game's FXAA takes the tone mapper's 0 - 1 output; the
  # add-on writes alpha 1, the game its input's). EXACT with ho_g02's fxaa00 (98f8155e0); 0.41 off before it.
  'WH2FXAA'     = @{ Folder = 'twwarhammer2'; Dump = 'dump_shader_twwarhammer2_pack\cso'; Shaders = '^fxaa00_'; Binds = 't0~sdr' }
  # Warhammer III (tw2_ 11-16: every replaced pixel shader tried): the tone mapper, bloom, flares, lens blood, the fog's light
  # draws (battlefog00-08, ours only under the rays or Fog Strength), the unit indicators and sharpening (no Gamma Correction
  # check: a pass on the tone mapper's output) and the vignette, each with its control caught. Left out: cutscene00 / 01,
  # sky00 and ui00 (their control not caught here), shadowcopy00-02 (depth output: nothing to compare), the point lights
  # and the sun mask (drawn only with the rays: test/tw_warhammer3_shaders 4 and 5), the compute passes (reflection, AO,
  # DOF, auto exposure: tests 2, 3, 6, 7 or none).
  'WH3'         = @{ Folder = 'twwarhammer3'; Dump = 'dump_shader_twwarhammer3_pack\cso'; Shaders = '^(t|bloom|lensflare|lensblood|battlefog|indicator|sharpening|vignette)\d+_'
                     NoGamma = '^sharpening\d+_'; FrameGamma = '2'; Modes = '0,1,2,3,4' }
  # Warhammer III's sky and depth of field with their own inputs (fix round 12-22): sky00 with the sun colour's scale at 1 / 7.61524207e-05
  # (g_cubemap_sun_colour_scale: at noise the whole output is under 1e-4, its control not caught); the depth of field's compute passes at
  # Depth of Field 1 (their images are floats): dofcoc00 with inv_projection the identity (the view depth = the raw depth), a tilt shift of a
  # tenth of the depth's range (g_dof_tilt_shift_angles, in pixels x half the picture), both depth buffers and the far cut-off on and
  # Shogun2CS's focal info, the heat haze under a pixel (more reads past the picture's edge: 0 in the game, the edge's texel here, on purpose); doffocus00 with eight focus points, a cross of five pixels, no reset and no average with the frame before (every
  # group of the test's full-screen dispatch writes the one focal info).
  # dof00 and dofbg00 take the mean of the game's random taps: test/tw_wh3_dof.
  'WH3PS'       = @{ Folder = 'twwarhammer3'; Dump = 'dump_shader_twwarhammer3_pack\cso'; Shaders = '^(sky00|dofcoc00|doffocus00)_'; Target = 'float'
                     Settings = 'dof=1'
                     Registers = @{ '^sky00_' = 'cb_environment[5]=13131.5'
                                    '^dofcoc00_' = 'camera[26]=1,0,0,0;camera[27]=0,1,0,0;camera[28]=0,0,1,0;camera[29]=0,0,0,1;Depth_of_field_cb[3]=0.0002,0.0003,u8;Depth_of_field_cb[36]=0.1,u0,0.02,u1;Depth_of_field_cb[37]=u1'
                                    '^doffocus00_' = 'Depth_of_field_cb[3]=0,0,u8;Depth_of_field_cb[35]=0,0,u5,1;Depth_of_field_cb[36]=1.5,u0,0.02,u1' }
                     Textures = @{ '^dofcoc00_' = 't_distortion_srv=0.9;t_focal_depth=0.5,0.25,0.35,0.15,0.6,0.85' } }
  # Troy and Pharaoh: their tone mappers, bloom and flares, and the other replaced screen passes that pass here with their
  # control caught (fix round 2026-11-16: tools/tw/troy/vanilla_exact_tp_1116.txt; Troy fxaa00 and menuvideo01 since tw2_ 11-16:
  # the decompile's (int) casts on fxaa00's end-of-edge mask, menuvideo01's sRGB decode the game doesn't do; menuvideo01 without
  # the Gamma Correction check, as menuvideo00: its control isn't caught in Rendering Mode SDR). Left out, each with
  # its reason there:
  # the UI, cinematics and fire02 (their control not caught: outputs the inputs here don't move); sharpening, chromatic
  # aberration, menuvideo00, Troy's ui03 and photo02 / 04 (the Gamma Correction check, made for the tone mappers, on a pass
  # that takes the tone mapper's output); compute shaders (autoexposure00); passes with their own WARP tests (fog, AO, SSR).
  # Pharaoh's DOF composite (dof00 / 01, R-210): a pixel shader that reads the frame from a RWTexture2D and writes it back
  # (tests.cpp: the texture's copy is the draw's output).
  # PharaohLight: its unit indicators, drawn into the light buffer before the tone mapper.
  'Troy'        = @{ Folder = 'twtroy'; Dump = 'dump_shader_twtroy_pack\cso'; FrameGamma = '2'; Modes = '0,1,2,3,4'
                     Shaders = '^(t|bloom|lensflare|chromatic|godrays|vignette|skydome|markershighlight|fxaa)\d+_|^(photo0[13]|menuvideo01)_'
                     NoGamma = '^menuvideo01_' }
  'Pharaoh'     = @{ Folder = 'twpharaohdynasties'; Dump = 'dump_shader_twpharaohdynasties_pack\cso'; FrameGamma = '2'; Modes = '0,1,2,3,4'
                     Shaders = '^(t|bloom|lensflare|lensblood|godrays|vignette|skydome|fxaa)\d+_|^(fire0[01]|photo0[1-4]|dof0[01])_'
                     StockBloom = '^(t0[1-4]|bloom0[01]|dof0[01])_' }
  'PharaohLight' = @{ Folder = 'twpharaohdynasties'; Dump = 'dump_shader_twpharaohdynasties_pack\cso'; Shaders = '^highlightindicator\d+_'; Target = 'float' }
  # Rome Remastered (Feral's port, no names): the resolve (resolve.hlsli: screen size, luma off, brightness 1; gamma 2.2,
  # white scale, exposure, shadow boost; its falloff, the vignette's ellipse and power; its scale and strength; tint, LUT
  # strength), the bright pass (threshold, scale, cap; texel size; its source is a 0 - 1 mask here: no names), the flare
  # (alpha scale, discard below).
  'RomeR'       = @{ Folder = 'twromeremastered'; Dump = 'dump_shader_twromeremastered_pack\cso'; Shaders = '^(t|bloom|lensflare)\d+_'
                     Registers = @{ '^t\d+_' = 'cb0[0]=u3840,u2160,0,1;cb0[1]=2.2,1,1,0.2;cb0[2]=11,0.9,1.2,2;cb0[3]=0.5,0.6,0,1;cb0[4]=1,1,1,0.8'
                                    '^bloom01_' = 'cb0[0]=0.35,1,8,0;cb0[1]=0.00026041668,0.00046296296,0,0'; '^lensflare00_' = 'cb7[4]=1,0.05,0,0' } }
  # Rome Remastered's other replaced pixel shaders (cutscene, distortion, FXAA, SMAA's last pass).
  'RomeRPS'     = @{ Folder = 'twromeremastered'; Dump = 'dump_shader_twromeremastered_pack\cso'; Shaders = '^(cutscene|distortion|fxaa|smaa)\d+_' }
  # Ryse (rys2_ 11-16): every replaced shader exact here with its control caught; post00 / 01 / 03 and upscale00 with
  # their screen constants: RyseSrgb / RysePost. Left out: taa00 (0.0084 off with the sRGB views of RyseSrgb: its
  # history t5 is read between texels, reprojected by the noise constants, where the hardware's sRGB-view filtering and
  # ours in float differ by up to a code value; upscale00 off the texel centres is 0.0019 off the same way); sunshadow00
  # / 02 / 04 (exact, the control not caught with these inputs: test/tw_ryse_shadow_skip has them against the game's
  # bytes with casters).
  'Ryse'        = @{ Folder = 'rysesonofrome'; Dump = 'dump_shader_ryse'
                     Shaders = '^(tonemap|shafts|smaa|mb|dof|video|ssdo)\d+_|^post02_|^sunshadow0[13]_' }
  # Ryse's upscale reads its input through an sRGB view (g10_ 11-22, t<slot>~srgb): the game's side an sRGB view of 8-bit
  # codes (the hardware decodes), the add-on's those codes in a float texture, as the FP16 clone holds them (ours decode
  # by hand); the screen's uv at texel centres (screen_uv), where filtering before or after the decode agree, and its
  # vParams the screen size (noise there read between texels). post00 / 01 / 03 read no sRGB view: their old 0.29 - 0.63
  # came from noise in PS_ScreenSize (the screen size and texel size here).
  'RyseSrgb'    = @{ Folder = 'rysesonofrome'; Dump = 'dump_shader_ryse'; Shaders = '^upscale00_'; Settings = 'screen_uv=1'; Binds = 't0~srgb'
                     Registers = @{ '^upscale00_' = 'PER_BATCH[0]=3840,2160,0,0' }; WarpGate = '^upscale00_' }
  # Ryse's TAA (R-338): its current frame (t4) and history (t5) through sRGB views as upscale00's t0, its object motion
  # (t3, _tex3) 127/255 everywhere: no motion, the history read at the texel centres (noise motion sent it between texels
  # and its output to 1e9: 0.33 off on WARP; 0.00095 at the centres), the screen's uv at texel centres, its
  # PS_ScreenSize the screen (zw 0.5 / size, as post's). WarpGate (ATN 12-04, as upscale00): 0.0019 on the 5090.
  'RyseTaa'     = @{ Folder = 'rysesonofrome'; Dump = 'dump_shader_ryse'; Shaders = '^taa00_'; Settings = 'screen_uv=1'; Binds = 't4~srgb;t5~srgb'
                     Registers = @{ '^taa00_' = 'PER_BATCH[6]=3840,2160,0.00013020834,0.00023148148' }
                     Textures = @{ '^taa00_' = '_tex3=0.498039216' }; WarpGate = '^taa00_' }
  'RysePost'    = @{ Folder = 'rysesonofrome'; Dump = 'dump_shader_ryse'; Shaders = '^post0[013]_'; Settings = 'screen_uv=1'
                     Registers = @{ '^post0[01]_' = 'PER_BATCH[3]=3840,2160,0.00013020834,0.00023148148'
                                    '^post03_' = 'PER_BATCH[2]=3840,2160,0.00013020834,0.00023148148' } }
  # Divinity 1: the tone map (tw_divinity1's), bloom, depth of field, UI, SMAA's edges, vignette.
  'Divinity1'   = @{ Folder = 'divinityoriginalsinenhanced'; Dump = $Divinity1
                     Shaders = '^(tonemap|bloom|dof|ui|smaa|smaa_light|vignette)\d+_'
                     Settings = 'bloom=1,vignette=1,depth_of_field=1' }
  # Divinity 2: PPApplyLUT, bloom, the UI and the sight / outline passes (Off keeps the game's levels; the modded modes'
  # UI-relative ones are its own), the fog and the vignette at their rows' 1 (the game's).
  # outlines03: its view z of 30 lies before some of the scene's depths and behind others.
  'Divinity2'   = @{ Folder = 'divinity2originalsindefinitive'; Dump = $Divinity2; Shaders = '^(t01|bloom00|ui00|outlines0[0-3]|fog0[01]|vignette0[01])_'
                     Settings = 'vignette=1,fog_strength=1'
                     Inputs = @{ '^outlines03_' = 'TEXCOORD1=30,30,30,30' }; Registers = @{ '^outlines03_' = 'PerView[13]=100,1,3840,2160' } }
  # Its auto exposure's first downsample (autoexposure00, Modded Auto Exposure off) on the scene ramp with one +infinity
  # texel (t0~scene_inf): "Base" gives a 0 - 1 mask, which never reaches the game's log2 above 2, and the control's swap
  # lands on the non-finite guard (any infinity or NaN <-> a NaN in rgb), which only an infinity tells apart.
  'Divinity2AE' = @{ Folder = 'divinity2originalsindefinitive'; Dump = $Divinity2; Shaders = '^autoexposure00_'; Binds = 't0~scene_inf' }
  'Tales'       = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^(tonemap|lut)\d+_' }
  'TalesVideo'  = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^video\d+_' }
  # Tales' lighting passes and Expeditions' sky light write the scene colour: Target 'float'.
  # Tales' deferred sun lighting (lighting00-05) with its Extra rows at the game's 1 (filter scale, sun shadow distance,
  # shadow edge colour, sun haze), Smooth Volumetric Light off, the rays unbound, our GI off. Its view depth positive
  # (cb1[57], UE's device Z to depth: 1 / (0.1 z + 0.001), 10 - 1000): noise made it negative, the haze visibility's
  # lerps then ran outside 0 - 1 and its tint below 0, where Sun Haze's pow(max(tint, 0)) parts from the game's multiply
  # (0.41 off). With a depth past the near plane the visibility is a lerp of t6's 8-bit values: the tint stays >= 0.
  'TalesLighting' = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^lighting\d+_'; Target = 'float'
                       Settings = 'filter_scale=1,sun_shadow_distance=1,shadow_edge_color=1,sun_haze=1'
                       Registers = @{ '^lighting\d+_' = 'cb1[57]=0,0,0.1,-0.001' } }
  # The same under our GI (SI.gtvbgi 1: GT-VBGI, the rays' bounce light or path tracing, t42 unbound here) against the
  # game's bytes with Bandai's GI strength (cb0[69].y) 0: only Bandai's GI add goes, its colour on the fill light stays.
  'TalesGI'     = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^lighting\d+_'; Target = 'float'
                     Settings = 'filter_scale=1,sun_shadow_distance=1,shadow_edge_color=1,sun_haze=1,gtvbgi=1'
                     Registers = @{ '^lighting\d+_' = 'cb0[69]=0.55,0,0.65,0.45;cb1[57]=0,0,0.1,-0.001' } }
  # With Game's GI Under the Open Sky (SI.gtvbgi 2): the game's bytes as they are, Bandai's add x the AO without its 0.3
  # floor (these inputs' AO stays above 0.3: the floor itself is not exercised here).
  'TalesGIOpenSky' = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^lighting\d+_'; Target = 'float'
                        Settings = 'filter_scale=1,sun_shadow_distance=1,shadow_edge_color=1,sun_haze=1,gtvbgi=2'
                        Registers = @{ '^lighting\d+_' = 'cb1[57]=0,0,0.1,-0.001' } }
  # The rays' AO and Path-Traced Ambient (t41: one texture read in place of Bandai's AO, t5) against the game's bytes
  # reading that texture as its AO: Bandai's AO input replaced, nothing else.
  'TalesLightingRays' = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^lighting\d+_'; Binds = 't41>t5'; Target = 'float'
                           Settings = 'filter_scale=1,sun_shadow_distance=1,shadow_edge_color=1,sun_haze=1' }
  # Bandai's ten toon lighting passes (toon00-09): our GI off and our AO unbound, the game's bytes; with t41 in place of
  # Bandai's AO (t6), the game's bytes reading that texture as its AO.
  'TalesToon'   = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^toon\d+_'; Target = 'float' }
  'TalesToonRays' = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^toon\d+_'; Binds = 't41>t6'
                       Target = 'float' }
  # Bandai's deferred local lights (locallight00): the helper's torch shadows unbound (t42 / b9), the game's bytes.
  'TalesLocalLight' = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^locallight\d+_'; Target = 'float'
                         Registers = @{ '^locallight\d+_' = "cb1[0]=0,0,0,0.000001;cb1[1]=1,0.8,0.6,0;cb1[2]=0,0,1,0;cb1[4]=-2,1,1,0;cb0[123]=$screen" } }
  'Expeditions' = @{ Folder = 'expeditionsrome'; Dump = 'dump_shaders_Expeditions_rome'; Shaders = '^(t|lut)\d+_' }
  # Expeditions' other replaced pixel shaders (R-290, skill audit expeditions.md: the table had the tone mappers and LUT
  # builders only): the outlines, sharpening, the cutscene, god rays, the fog and the AO passes.
  # godrays01 lit (Registers: noise left its bright pass, depth mask or fades at 0, a black output the control can't see):
  # threshold 0, tint 1 / 0.8 / 0.6, the depth mask 1, the edge fade over the screen, the sun at its centre.
  'ExpeditionsPS' = @{ Folder = 'expeditionsrome'; Dump = 'dump_shaders_Expeditions_rome'; Shaders = '^(outline|sharpen|cutscene|godrays|fog|ao)\d+_'
                       Registers = @{ '^godrays01_' = 'cb0[0]=0.5,0.5,0,0;cb0[5]=0,0,1,1;cb0[6]=0,0,1,1;cb0[7]=1,1,0,0;cb0[8]=1,0.8,0.6,0;cb1[61]=0,1,0,-1' } }
  # The four newer SDR presets (Reset, Rendering Mode SDR, Output SDR: the button, and a first start without Windows HDR):
  # the tone mappers on the scene ramp at Output SDR (Peak, Paper White and UI white 100 nits) with Gamma Correction as
  # Reset leaves it, against the game's bytes.
  'TroySdr'     = @{ Folder = 'twtroy'; Dump = 'dump_shader_twtroy_pack\cso'; Shaders = '^t\d+_'; Settings = 'swap_chain_encoding=2,gamma_correction=1' }
  'WH2Sdr'      = @{ Folder = 'twwarhammer2'; Dump = 'dump_shader_twwarhammer2_pack\cso'; Shaders = '^t\d+_'
                     Settings = 'swap_chain_encoding=2,gamma_correction=1' }
  'RomeRSdr'    = @{ Folder = 'twromeremastered'; Dump = 'dump_shader_twromeremastered_pack\cso'; Shaders = '^t\d+_'
                     Settings = 'swap_chain_encoding=2,gamma_correction=1'
                     Registers = @{ '^t\d+_' = 'cb0[0]=u3840,u2160,0,1;cb0[1]=2.2,1,1,0.2;cb0[2]=11,0.9,1.2,2;cb0[3]=0.5,0.6,0,1;cb0[4]=1,1,1,0.8' } }
  'Shogun2Sdr'  = @{ Folder = 'twshogun2completeedition'; Dump = 'dump_shader_shogun2_pack\cso'; Shaders = '^tonemap\d+_'; Settings = 'swap_chain_encoding=2' }
  # The UE games' SDR encode (g10_ 11-22: Output SDR, Peak, Paper White and UI unused): the tone mappers and LUT builders
  # against the game's bytes.
  'TalesSdr'    = @{ Folder = 'talesofarise'; Dump = 'dump_shaders_tales_of_arise'; Shaders = '^(tonemap|lut)\d+_'; Settings = 'swap_chain_encoding=2' }
  'ExpeditionsSdr' = @{ Folder = 'expeditionsrome'; Dump = 'dump_shaders_Expeditions_rome'; Shaders = '^(t|lut)\d+_'; Settings = 'swap_chain_encoding=2' }
  # Expeditions' sky light passes (skylight00-02): Path-Traced Ambient's switch (t120) unbound, the game's bytes. The View's
  # BufferSizeAndInvSize (cb1[127]) the test's frame: skylight00's distance field AO upsample divides by its half (noise: NaN).
  'ExpeditionsSky' = @{ Folder = 'expeditionsrome'; Dump = 'dump_shaders_Expeditions_rome'; Shaders = '^skylight\d+_'; Target = 'float'
                        Registers = @{ '^skylight\d+_' = "cb1[127]=$screen" } }
  # The switch bound: against the game's bytes with its diffuse sky light at 0 (SkyIrradianceEnvironmentMap c163-c169 and
  # the occlusion tint cb0[1].xyz 0 in both): everything else (specular, subsurface sky) the game's. Binds' check: with
  # the game's own sky the switch changes the output (the diffuse sky light goes).
  'ExpeditionsSkyPaths' = @{ Folder = 'expeditionsrome'; Dump = 'dump_shaders_Expeditions_rome'; Shaders = '^skylight\d+_'; Binds = 't120=1'
                             Target = 'float'
                             Registers = @{ '^skylight\d+_' = "cb1[163]=0,0,0,0;cb1[164]=0,0,0,0;cb1[165]=0,0,0,0;cb1[166]=0,0,0,0;cb1[167]=0,0,0,0;cb1[168]=0,0,0,0;cb1[169]=0,0,0,0;cb0[1]=0,0,0,0.5;cb1[127]=$screen" } }
}

# The build's flags (CMakeLists.txt): fxc with the target's major / minor, NDEBUG, /Gec, /O3.
function Compile-Shader([string]$Source, [string]$ShaderProfile, [string]$Output) {
  $match = [regex]::Match($ShaderProfile, '^\w+_(\d)_(\d)$')
  $arguments = @($Source, '/T', $ShaderProfile, '/D', "__SHADER_TARGET_MAJOR=$($match.Groups[1].Value)",
                 '/D', "__SHADER_TARGET_MINOR=$($match.Groups[2].Value)", '/DNDEBUG', '/Gec', '/nologo', '/O3', '/E', 'main', '/Fo', $Output)
  # fxc's warnings go to stderr, which Windows PowerShell would turn into errors here.
  $ErrorActionPreference = 'Continue'
  & $Fxc @arguments 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  return $LASTEXITCODE -eq 0
}

$wanted = if ($Games) { Get-PartNames $Games $table.Keys } else { $table.Keys }
$manifest = @()
foreach ($game in $table.Keys) {
  if ($wanted -notcontains $game) { continue }
  $entry = $table[$game]
  $folder = if ([IO.Path]::IsPathRooted($entry.Dump)) { $entry.Dump } else { Join-Path $Dumps $entry.Dump }
  # Its csos by file name, in the folder or below (in-game dumps keep later ones in subfolders; the first found).
  $csos = @{}
  Get-ChildItem -LiteralPath $folder -Recurse -Filter '*.cso' | ForEach-Object { if (-not $csos.ContainsKey($_.Name)) { $csos[$_.Name] = $_.FullName } }
  $out = Join-Path $testBuild "cso\$game"
  New-Item -ItemType Directory -Force -Path $out | Out-Null
  $sources = Get-ChildItem -LiteralPath (Join-Path $repairRoot "src\games\$($entry.Folder)\shaders") -Filter '*.hlsl' |
             Where-Object { $_.Name -match $entry.Shaders -and $_.Name -match '(^|_)(0x[0-9A-F]{8})\.(\w+_\d_\d)\.hlsl$' } | Sort-Object Name
  if (-not $sources) {
    $nothing = "NOTHING RAN for ${game}: no shader file $($entry.Shaders) in $($entry.Folder)"
    if ($Games) { throw $nothing } else { $nothing }
  }
  foreach ($file in $sources) {
    $null = $file.Name -match '(^|_)(0x[0-9A-F]{8})\.(\w+_\d_\d)\.hlsl$'
    $hash = $Matches[2]
    $target = $Matches[3]
    $gameCso = $csos["$hash.$target.cso"]
    if (-not $gameCso) { $gameCso = $csos.Keys | Where-Object { $_ -like "$hash.*.cso" } | Sort-Object | Select-Object -First 1 | ForEach-Object { $csos[$_] } }
    if (-not $gameCso) { $gameCso = Join-Path $folder "$hash.$target.cso" }
    $addonCso = Join-Path $out ($file.BaseName + '.cso')
    if (-not (Compile-Shader $file.FullName $target $addonCso)) { Remove-Item -LiteralPath $addonCso -ErrorAction SilentlyContinue }
    $registers = if ($entry.Registers) { ($entry.Registers.Keys | Where-Object { $file.Name -match $_ } | ForEach-Object { $entry.Registers[$_] }) -join ';' } else { '' }
    $settings = @($entry.Settings) + @(if ($entry.ShaderSettings) { $entry.ShaderSettings.Keys | Where-Object { $file.Name -match $_ } | ForEach-Object { $entry.ShaderSettings[$_] } })
    $frameGamma = if ($entry.NoGamma -and $file.Name -match $entry.NoGamma) { '' } else { $entry.FrameGamma }
    $inputs = if ($entry.Inputs) { ($entry.Inputs.Keys | Where-Object { $file.Name -match $_ } | ForEach-Object { $entry.Inputs[$_] }) -join ';' } else { '' }
    $textures = if ($entry.Textures) { ($entry.Textures.Keys | Where-Object { $file.Name -match $_ } | ForEach-Object { $entry.Textures[$_] }) -join ';' } else { '' }
    $warpGate = if ($entry.WarpGate -and $file.Name -match $entry.WarpGate) { 'warp' } else { '' }
    $stockBloom = if ($entry.StockBloom -and $file.Name -match $entry.StockBloom) { 'stock' } else { '' }
    $ownAlpha = if ($entry.OwnAlpha -and $file.Name -match $entry.OwnAlpha) { 'alpha' } else { '' }
    $manifest += "$game`t$($file.BaseName -replace '\.\w+_\d_\d$', '')`t$gameCso`t$addonCso`t$(($settings | Where-Object { $_ }) -join ',')`t$registers`t$frameGamma`t$($entry.Modes)`t$($entry.Binds)`t$inputs`t$textures`t$($entry.Target)`t$warpGate`t$stockBloom`t$ownAlpha"
  }
}
[IO.File]::WriteAllLines($manifestPath, [string[]]$manifest)

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=$triple /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 `
    /I $repairRoot "$testRoot\tests.cpp" /Fe:vanilla_exact.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'Vanilla-exact test compile failed' }
}
if ($BuildOnly) { return }
$ErrorActionPreference = 'Continue'
$arguments = @($manifestPath)
if ($NoMutants) { $arguments += '--no-mutants' }
if ($Dump) { $arguments += @('--dump', $Dump) }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_vanilla_exact (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'vanilla_exact.exe') @arguments
  if ($LASTEXITCODE -ne 0) { throw 'Vanilla-exact test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
