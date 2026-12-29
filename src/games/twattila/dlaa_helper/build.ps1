# Builds renodx-tw-dlaa64.exe (the Total War DLAA helper, x64; see main.cpp) into build\tw_dlaa_helper (or the folder
# given as the first argument). It is not a CMake target (the repository's targets are addons); ship it next to the addon
# with nvngx_dlss.dll (and nvngx_dlssd.dll for Ray Reconstruction; for frame generation Streamline's sl.interposer.dll,
# sl.common.dll, sl.dlss_g.dll, sl.reflex.dll, sl.pcl.dll and nvngx_dlssg.dll; for DXR 1.2 the Agility SDK's
# D3D12\D3D12Core.dll; for FSR amd_fidelityfx_loader_dx12.dll, amd_fidelityfx_upscaler_dx12.dll, amd_fidelityfx_framegeneration_dx12.dll and amd_fidelityfx_denoiser_dx12.dll; for XeSS libxess.dll, libxess_fg.dll and libxell.dll). The ray tracing shaders (rt_*.cs_6_5.hlsl; rt_trace also for shader model 6.9 with opacity
# micromaps) are compiled with bin\dxc.exe (DXC 1.9.2609.5, Microsoft's v1.9.2609 release: its dxc.exe, dxcompiler.dll
# and dxil.dll) into headers in that folder.
$root = Resolve-Path "$PSScriptRoot\..\..\..\.."
$out = if ($args.Count -gt 0) { $args[0] } else { Join-Path $root "build\tw_dlaa_helper" }
# Absolute (a relative folder is the caller's): the exe's -ffile-prefix-map below needs the full path.
$out = [IO.Path]::GetFullPath([IO.Path]::Combine((Get-Location).ProviderPath, $out))
New-Item -ItemType Directory -Force $out | Out-Null
Set-Location $out
# Any failed step ends the script with exit 1 (a failed -ErrorAction Stop copy alone would only end its statement).
trap { break }
# The old exe goes first: a failed build (a shader's or the helper's) leaves none and fails the script.
Remove-Item "$out\renodx-tw-dlaa64.exe" -ErrorAction SilentlyContinue
if (Test-Path "$out\renodx-tw-dlaa64.exe") { throw "$out\renodx-tw-dlaa64.exe could not be deleted (still running?)" }
# The SDKs below sit in build\downloads (never committed); a new worktree links the main tree's. Checked before any
# shader or the SHaRC fetch: that fetch made a real build\downloads folder, which then blocked the junction.
if (-not (Test-Path "$root\build\downloads")) {
  throw "No build\downloads in $root, no helper built: link the main tree's (cmd /c mklink /J `"$root\build\downloads`" <main tree>\build\downloads)"
}
# RENODX_TW_CONTROL_DEFINES set (names, space-separated: the fidelity fixes' CONTROL_*, rt_path.hlsli and rt_d3d12.hpp
# BakeCutoff, NOISE_SEED_TERM: the harness seeds' IGN term, rt_scene.hlsli and rt_d3d12.hpp RENODX_TW_NOISE_SEED): every
# shader and the helper built with them, an A / B or lab helper of its own (tests only, never a player's).
$control_defines = @($env:RENODX_TW_CONTROL_DEFINES -split ' ' | Where-Object { $_ } | ForEach-Object { '-D', $_ })
# RENODX_TW_STRICT_FLOAT set: IEEE floats in every shader (-Gis), so that two builds of the same code can be told equal byte for byte.
$strict_float = @(if ($env:RENODX_TW_STRICT_FLOAT) { '-Gis' })
# Said loudly, and marked in the output folder (CONTROL_BUILD.txt; a release / pack step refuses a folder that has it).
Remove-Item "$out\CONTROL_BUILD.txt" -ErrorAction SilentlyContinue
if ($control_defines -or $strict_float) {
  Write-Warning "CONTROL BUILD (tests only, never a player's): $env:RENODX_TW_CONTROL_DEFINES $strict_float"
  Set-Content -Path "$out\CONTROL_BUILD.txt" -Value "CONTROL BUILD (tests only): $env:RENODX_TW_CONTROL_DEFINES $strict_float"
}
# A shader that fails to compile fails the build (no helper with an older shader header). Each -Fh header's array name (-Vn)
# is kept by its file name for kernels.cpp below. RENODX_SHADER_CACHE set (lab builds only, never a release): the folder of
# a caching dxc.exe that gives the compiler's own bytes.
$kernels = [ordered]@{}
# Shader Execution Reordering: the DXR 1.2 builds that also get a sorted twin, _ser (DxcSorted): the Light Bounce's paths and SHaRC's update,
# as RTXPT sorts its path tracer and that tracer's SHaRC training pass, not its reflection pass [NV: RTXPT Rtxpt\Shaders\PathTracerSample.hlsl
# :142-155, Rtxpt\Sharc\SharcIntegration.cpp:345-346, Rtxpt\Shaders\IntroSample\RTReflections.hlsl:82]. And ReSTIR PT's start, not its reuse passes nor the water's paths [NV: Falcor 759aad0
# PathTracer.h:181 and Source\Modules\ReSTIRPathTracing; RTXDI FullSample GlassPass.hlsl].
$sorted_builds = '^((rt_path(_sharc)?(_one|_gi)?(_rows|_nrd)?|rt_sharc_update(_d3r2)?(_regir)?)_omm(_neeat)?|rt_pt_initial(_nrd)?(_matte)?_omm)(_materials)?\.h$'
$sorted_twins = [Collections.Generic.List[string]]::new()
Remove-Item "$out\rt_path_ser*.h" -ErrorAction SilentlyContinue  # their names before
function Dxc {
  & $(if ($env:RENODX_SHADER_CACHE) { "$env:RENODX_SHADER_CACHE\dxc.exe" } else { "$root\bin\dxc.exe" }) @args @control_defines @strict_float
  if ($LASTEXITCODE -ne 0) { throw "dxc failed (exit $LASTEXITCODE): $($args -join ' ')" }
  $header = [IO.Path]::GetFileName($args[[Array]::IndexOf($args, '-Fh') + 1])
  $kernels[$header] = $args[[Array]::IndexOf($args, '-Vn') + 1]
  if ($header -match $sorted_builds) { DxcSorted @args }
}
# NVIDIA's RTXDI-Library 3.2 (NVIDIA RTX SDKs License, github.com/NVIDIA-RTX/RTXDI-Library: commit
# b67f61cd0bfa6792acbf5429bb29a68ee5cdd808) for ReSTIR GI's boiling filter and PT DI when it sits unmodified in
# build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd (a copy of that commit, never committed here; the build never
# fetches it). Without it the build fails.
# Every SDK below that is not in place is listed in $sdk_missing and fails the build before the helper's compile, with
# all of them named: a helper built without one would lack its feature without a word (12-10: helpers built in fresh
# worktrees, without build\downloads, shipped without RTXDI, NVAPI, OMM and Aftermath).
$sdk_missing = @()
$rtxdi = Join-Path $root "build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd"
$rtxdi_found = Test-Path "$rtxdi\Include\Rtxdi\DI\Reservoir.hlsli"
if ($rtxdi_found) { "RTXDI b67f61cd: found ($rtxdi)" } else { $sdk_missing += "RTXDI 3.2 b67f61cd ($rtxdi)" }
# With it Torch Light in Path-Traced GI's T1 and T2 (PT DI step 3, PATH_REGIR: rt_rtxdi_bridge.hlsli's ReGIR) in every
# includer of rt_path.hlsli (their every function body compiled) and rt_lights' twins (TORCH_IRRADIANCE: its torch light at
# each pixel, in builds of their own: in rt_lights it took registers from every rt_lights); its ReGIR
# build (rt_light_pdf, rt_regir_presample) and its C++ (RTXDI's ReGIR.cpp, RISBufferSegmentAllocator.cpp beside main.cpp; RtxdiUtils.cpp
# for Path-Traced Torch Light's reservoir layout and neighbour offsets).
$regir = if ($rtxdi_found) { @('-D', 'PATH_REGIR', '-I', "$rtxdi\Include") } else { @() }
# NVIDIA's adaptive light sampling (NEE-AT; its passes and its licences: below, rt_neeat_first) picks the torches at the paths' hits too:
# DxcHits compiles every build of the hybrid's that lights a hit twice, with the light grid alone and, _neeat, with NEE-AT alone
# (PATH_NEEAT: rt_path.hlsli NeeatTorchLight; rt_d3d12.hpp neeat_twins_ runs the one a request needs). ReSTIR PT and the unified mode
# keep the light grid.
$rtxpt = Join-Path $root "build\downloads\rtxpt\extracted\RTXPT-303b408a"
$donut = Join-Path $root "build\downloads\donut\extracted\Donut-e50042f4"
$neeat_files = @{
  "$rtxpt\Rtxpt\Shaders\Libraries\LightsBaker\LightsBaker.hlsl"        = '0CEEFE9CDFD51C3980E4CD7864A61535D720F316E9CDC282959BDB2061C9148D'
  "$rtxpt\Rtxpt\Shaders\PathTracer\Lighting\LightSampler.hlsli"       = '0700A2BB3383992EF24D93FB2A5EBB75CD43401C5E5C8BA6379343835C3E1936'
  "$rtxpt\Rtxpt\Shaders\Libraries\NEE-AT\NEEATBaker.hlsli"            = '432CB9D224A3BA0E3693BE4B9CD94D78D37B6DA951D2DBFAB2D5F3DA426F23D2'
  "$rtxpt\Rtxpt\Shaders\Libraries\NEE-AT\NEEATConfig.h"               = '16045F51B8A7769754BE1BCFD9B5B642B5419699B6A2DB0A6E25A3C58F3F4FE1'
  "$rtxpt\Rtxpt\Shaders\Libraries\NEE-AT\NEEATShared.hlsli"           = '912FE8E8313EDD4506BA6A9DFB7F3F95402A1A8BE25BF6D0E59D2C5D82797154'
  "$rtxpt\Rtxpt\Shaders\PathTracer\Lighting\PolymorphicLight.h"       = '520D3CD1B2A4D5D5C6A3B40822F7B8BB317C6B2EE7886A0A209218B6B556339C'
  "$rtxpt\Rtxpt\Shaders\PathTracer\Lighting\PolymorphicLight.hlsli"   = 'BC0CAA26353AD39C5CADB47AAE23DEBB910E915FE557533F719E23C9AE8C37FC'
  "$donut\include\donut\shaders\binding_helpers.hlsli"                = '90E57D553434B61FAE56E08DA0CB2FAE0090A44F2A94033090D185715095F988'
}
$neeat_found = $rtxdi_found
foreach ($file in $neeat_files.Keys) {
  if (-not (Test-Path $file) -or (Get-FileHash $file -Algorithm SHA256).Hash -ne $neeat_files[$file]) {
    $neeat_found = $false
    $sdk_missing += "NEE-AT, RTXPT 303b408a and Donut e50042f4 ($file)"
  }
}
# RTXPT's firefly filter stands in both of the two builds (rt_neeat.hlsli FireflyShare).
$firefly = if ($neeat_found) { @('-D', 'PATH_FIREFLY', '-D', 'TARGET_D3D12', '-I', "$rtxpt\Rtxpt\Shaders") } else { @() }
$neeat_paths = if ($neeat_found) { $firefly + @('-D', 'PATH_NEEAT') } else { @() }
function Twin($arguments, $ending) {
  $header = [Array]::IndexOf($arguments, '-Fh') + 1
  $arguments[$header] = $arguments[$header] -replace '\.h$', "$ending.h"
  $arguments[[Array]::IndexOf($arguments, '-Vn') + 1] += $ending.ToUpper()
  $arguments
}
# A compute build's sorted twin: the same defines and PATH_REORDER, as a library with a ray generation shader (rt_d3d12.hpp Sorted).
function DxcSorted {
  $twin = (Twin @($args) '_ser') -replace '^cs_6_9$', 'lib_6_9' -replace '\\rt_path\.cs_6_5\.hlsl$', '\rt_path_ser.lib_6_9.hlsl'
  $entry = [Array]::IndexOf($twin, '-E')  # ReSTIR PT's start is a library already
  if ($entry -ge 0) { $twin = @($twin[0..($entry - 1)]) + @($twin[($entry + 2)..($twin.Count - 1)]) }
  Dxc -D PATH_REORDER @twin
  $sorted_twins.Add([IO.Path]::GetFileName($twin[[Array]::IndexOf($twin, '-Fh') + 1]))
}
# A build whose paths' hits have a surface, and _materials: the hits read the game's own textures and constants (RT_HIT_MATERIALS: rt_material_hits.hlsli;
# rt_d3d12.hpp WithMaterials runs it while the scene has them).
$material_twins = [Collections.Generic.List[string]]::new()
function DxcMaterials {
  Dxc @args
  # Shader model 6.6 at least: dxc's 6.5 form loses the non-uniform mark of a texture read in a loop (the blends' layers).
  $twin = (Twin @($args) '_materials') -replace '^(cs|lib)_6_5$', '${1}_6_6'
  Dxc -D RT_HIT_MATERIALS @twin
  $material_twins.Add([IO.Path]::GetFileName($twin[[Array]::IndexOf($twin, '-Fh') + 1]))
}
function DxcHits {
  # The test rows have no materials; the cache fill's cells keep a surface's mean colour.
  $compile = if ($args -contains 'PATH_TEST_ROWS' -or $args[-1] -like '*\rt_cache_fill.cs_6_5.hlsl') { 'Dxc' } else { 'DxcMaterials' }
  & $compile @firefly @args
  if (-not $neeat_paths) { return }
  $twin = Twin @($args) '_neeat'
  & $compile @neeat_paths @twin
}
# The .cpp files relative to the tree, as main.cpp below (the exe's anonymous namespaces).
$rtxdi_source = "$($rtxdi.Substring("$root".Length + 1))\Source"
$regir_cpp = if ($rtxdi_found) { @("-imsvc$rtxdi\Include", "$rtxdi_source\ReGIR.cpp", "$rtxdi_source\RISBufferSegmentAllocator.cpp", "$rtxdi_source\RtxdiUtils.cpp", "$rtxdi_source\ReSTIRGI.cpp", "$rtxdi_source\ReSTIRPT.cpp") } else { @() }
# What the mirrors show, handed to Ray Reconstruction (rr_psr.hpp).
Dxc -nologo -T cs_6_0 -E main -O3 -Fh "$out\rr_psr.h" -Vn RR_PSR "$PSScriptRoot\rr_psr.hlsl"
# The add-on's last pass over the two colour guides, behind that (rr_guides.hpp).
Dxc -nologo -T cs_6_0 -E main -O3 -D RR_LAST_GUIDES_ROOT -Fh "$out\rr_last_guides.h" -Vn RR_LAST_GUIDES "$PSScriptRoot\..\aa_rr_guides_last.cs_5_0.hlsl"
# The 32-bit motion's copy into R32G32_FLOAT (motion_xy.hpp): DXIL for the D3D12 consumers, DXBC (bin\fxc.exe) for DLSS's
# D3D11 device.
Dxc -nologo -T cs_6_0 -E main -O3 -D MOTION_XY_ROOT -Fh "$out\motion_xy.h" -Vn MOTION_XY "$PSScriptRoot\motion_xy.hlsl"
& "$root\bin\fxc.exe" /nologo /T cs_5_0 /E main /O3 /Fh "$out\motion_xy_11.h" /Vn MOTION_XY_11 "$PSScriptRoot\motion_xy.hlsl"
if ($LASTEXITCODE -ne 0) { throw "fxc failed (exit $LASTEXITCODE): motion_xy.hlsl" }
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_trace.h" -Vn RT_TRACE "$PSScriptRoot\rt_trace.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -Fh "$out\rt_trace_omm.h" -Vn RT_TRACE_OMM "$PSScriptRoot\rt_trace.cs_6_5.hlsl"
# NRD Hit Distance AO (RT_SCENE_AO_HIT_DISTANCE, the add-on's default): rt_trace's NRD hit-distance route in builds of their
# own, so rt_trace stays the open share to the byte (Faster AO, and older add-ons without the bit).
Dxc -nologo -T cs_6_5 -E main -O3 -D NRD_AO_HIT_DISTANCE -Fh "$out\rt_trace_ao_hit.h" -Vn RT_TRACE_AO_HIT "$PSScriptRoot\rt_trace.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -D NRD_AO_HIT_DISTANCE -Fh "$out\rt_trace_ao_hit_omm.h" -Vn RT_TRACE_AO_HIT_OMM "$PSScriptRoot\rt_trace.cs_6_5.hlsl"
# The same with white noise, for AMD FSR Ray Regeneration (R-2413; its guide asks for it), and that route's own passes.
Dxc -nologo -T cs_6_5 -E main -O3 -D NRD_AO_HIT_DISTANCE -D WHITE_NOISE_SITES -Fh "$out\rt_trace_ao_hit_white.h" -Vn RT_TRACE_AO_HIT_WHITE "$PSScriptRoot\rt_trace.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -D NRD_AO_HIT_DISTANCE -D WHITE_NOISE_SITES -Fh "$out\rt_trace_ao_hit_white_omm.h" -Vn RT_TRACE_AO_HIT_WHITE_OMM "$PSScriptRoot\rt_trace.cs_6_5.hlsl"
foreach ($pass in 'pack', 'finish') {
  foreach ($place in 'trace', 'bounce', 'reflect', 'torches') {
    Dxc -nologo -T cs_6_5 -E main -O3 -D "RRG_$($place.ToUpper())" -Fh "$out\rt_rrg_${pass}_$place.h" -Vn "RT_RRG_$($pass.ToUpper())_$($place.ToUpper())" "$PSScriptRoot\rt_rrg_$pass.hlsl"
  }
}
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_rrg_check.h" -Vn RT_RRG_CHECK "$PSScriptRoot\rt_rrg_check.hlsl"
# RT AO at Half Resolution (NVIDIA) (R-1994; dlaa_bridge.h RT_SCENE_AO_HALF): RTXPT's three passes, the trace with its OMM
# twin. Plain .hlsl files: the add-on's CMake glob builds every *.cs_6_5.hlsl here (rt_ao_filter needs a define).
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_ao_half.h" -Vn RT_AO_HALF "$PSScriptRoot\rt_ao_half.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -Fh "$out\rt_ao_half_omm.h" -Vn RT_AO_HALF_OMM "$PSScriptRoot\rt_ao_half.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -D AO_SPATIAL -Fh "$out\rt_ao_spatial.h" -Vn RT_AO_SPATIAL "$PSScriptRoot\rt_ao_filter.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -D AO_TEMPORAL -Fh "$out\rt_ao_temporal.h" -Vn RT_AO_TEMPORAL "$PSScriptRoot\rt_ao_filter.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_lights.h" -Vn RT_LIGHTS "$PSScriptRoot\rt_lights.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -Fh "$out\rt_lights_omm.h" -Vn RT_LIGHTS_OMM "$PSScriptRoot\rt_lights.cs_6_5.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_fog.h" -Vn RT_FOG "$PSScriptRoot\rt_fog.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -Fh "$out\rt_fog_omm.h" -Vn RT_FOG_OMM "$PSScriptRoot\rt_fog.cs_6_5.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_bounce.h" -Vn RT_BOUNCE "$PSScriptRoot\rt_bounce.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -Fh "$out\rt_bounce_omm.h" -Vn RT_BOUNCE_OMM "$PSScriptRoot\rt_bounce.cs_6_5.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -D HIT_DISTANCE_WORLD -Fh "$out\rt_bounce_far.h" -Vn RT_BOUNCE_FAR "$PSScriptRoot\rt_bounce.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 -D HIT_DISTANCE_WORLD -D OPACITY_MICROMAPS -Fh "$out\rt_bounce_far_omm.h" -Vn RT_BOUNCE_FAR_OMM "$PSScriptRoot\rt_bounce.cs_6_5.hlsl"
DxcHits -nologo -T cs_6_5 -E main -O3 @regir -Fh "$out\rt_path.h" -Vn RT_PATH "$PSScriptRoot\rt_path.cs_6_5.hlsl"
DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D OPACITY_MICROMAPS -Fh "$out\rt_path_omm.h" -Vn RT_PATH_OMM "$PSScriptRoot\rt_path.cs_6_5.hlsl"
DxcHits -nologo -T cs_6_5 -E main -O3 @regir -D REFLECT -Fh "$out\rt_reflect.h" -Vn RT_REFLECT "$PSScriptRoot\rt_path.cs_6_5.hlsl"
DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D REFLECT -D OPACITY_MICROMAPS -Fh "$out\rt_reflect_omm.h" -Vn RT_REFLECT_OMM "$PSScriptRoot\rt_path.cs_6_5.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 @regir -D REUSE -Fh "$out\rt_reuse.h" -Vn RT_REUSE "$PSScriptRoot\rt_path.cs_6_5.hlsl"
Dxc -nologo -T cs_6_9 -E main -O3 @regir -D REUSE -D OPACITY_MICROMAPS -Fh "$out\rt_reuse_omm.h" -Vn RT_REUSE_OMM "$PSScriptRoot\rt_path.cs_6_5.hlsl"
DxcHits -nologo -T cs_6_5 -E main -O3 @regir -D REFLECT_RESERVOIR -Fh "$out\rt_reflect_reservoir.h" -Vn RT_REFLECT_RESERVOIR "$PSScriptRoot\rt_path.cs_6_5.hlsl"
DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D REFLECT_RESERVOIR -D OPACITY_MICROMAPS -Fh "$out\rt_reflect_reservoir_omm.h" -Vn RT_REFLECT_RESERVOIR_OMM "$PSScriptRoot\rt_path.cs_6_5.hlsl"
# Builds used only with their switches (the builds above stay as without them): Torch and Fire Light in the Light Bounce
# (TORCHES_IN_BOUNCE: the reuse with a local light's sample a bounce texel, the local lights' trace that leaves them to it)
# Lean Reuse (REUSE_LEAN: the reuse's neighbours with fewer fetches), Near Reuse (REUSE_NEAR: fewer, nearer neighbours),
# the reflections of one sample a pixel (REFLECT_ONE_SAMPLE) and the paths of one ray a texel (PATH_ONE_SAMPLE): the same
# picture in fewer registers; Balanced ReSTIR Light's Raytraced reuse
# (REUSE_BALANCED_RAYTRACED: G1 Raytraced; its Basic is the plain builds since R-1940) as each of the four reuse builds; Grazing-Angle Reflections' twins of the reflections, of their one sample a pixel and of
# Own ReSTIR's reservoirs (rt_path.hlsli BACK_FACING_COSINE at 0.05, RTXPT's; the builds above keep 1e-3).
# The test rows' twins (PATH_TEST_ROWS: Sky Light at Path End and Short Ray Light Fix, rt_path.hlsli): of the paths, of
# their one ray a texel and of every reflection build above (not of SHaRC's: rt_d3d12.hpp paths_read_sharc), made on the first request
# that asks (rt_d3d12.hpp rows_twins_), so every other build stays hab's code.
# RENODX_TW_REFERENCE_BUILD set: ReSTIR GI's test switches' too (REUSE_TESTS: the paths and the
# reuse with PT DI step 2's suspects and bias correction, rt_path.hlsli REUSE_SUSPECTS; tests only, a player's helper has none).
$variants = @(@('rt_path', 'TORCHES_IN_BOUNCE REUSE', 'rt_reuse_lights', 'RT_REUSE_LIGHTS'), @('rt_lights', 'TORCHES_IN_BOUNCE', 'rt_lights_bounce', 'RT_LIGHTS_BOUNCE'),
              @('rt_path', 'REUSE_LEAN REUSE', 'rt_reuse_lean', 'RT_REUSE_LEAN'), @('rt_path', 'REUSE_NEAR REUSE', 'rt_reuse_near', 'RT_REUSE_NEAR'),
              @('rt_path', 'REUSE_BALANCED_RAYTRACED REUSE', 'rt_reuse_balanced_raytraced', 'RT_REUSE_BALANCED_RAYTRACED'),
              @('rt_path', 'REUSE_BALANCED_RAYTRACED TORCHES_IN_BOUNCE REUSE', 'rt_reuse_lights_balanced_raytraced', 'RT_REUSE_LIGHTS_BALANCED_RAYTRACED'),
              @('rt_path', 'REUSE_BALANCED_RAYTRACED REUSE_LEAN REUSE', 'rt_reuse_lean_balanced_raytraced', 'RT_REUSE_LEAN_BALANCED_RAYTRACED'),
              @('rt_path', 'REUSE_BALANCED_RAYTRACED REUSE_NEAR REUSE', 'rt_reuse_near_balanced_raytraced', 'RT_REUSE_NEAR_BALANCED_RAYTRACED'),
              @('rt_path', 'REFLECT_ONE_SAMPLE REFLECT', 'rt_reflect_one', 'RT_REFLECT_ONE'), @('rt_path', 'PATH_ONE_SAMPLE', 'rt_path_one', 'RT_PATH_ONE'),
              @('rt_path', 'REFLECT BACK_FACING_COSINE=0.05f', 'rt_reflect_graze', 'RT_REFLECT_GRAZE'),
              @('rt_path', 'REFLECT_ONE_SAMPLE REFLECT BACK_FACING_COSINE=0.05f', 'rt_reflect_one_graze', 'RT_REFLECT_ONE_GRAZE'),
              @('rt_path', 'REFLECT_RESERVOIR BACK_FACING_COSINE=0.05f', 'rt_reflect_reservoir_graze', 'RT_REFLECT_RESERVOIR_GRAZE'),
              @('rt_path', 'PATH_TEST_ROWS', 'rt_path_rows', 'RT_PATH_ROWS'), @('rt_path', 'PATH_ONE_SAMPLE PATH_TEST_ROWS', 'rt_path_one_rows', 'RT_PATH_ONE_ROWS'),
              @('rt_path', 'PATH_ONE_SAMPLE GI_RTXDI', 'rt_path_gi', 'RT_PATH_GI'), @('rt_path', 'PATH_ONE_SAMPLE GI_RTXDI PATH_TEST_ROWS', 'rt_path_gi_rows', 'RT_PATH_GI_ROWS'),
              @('rt_path', 'REFLECT PATH_TEST_ROWS', 'rt_reflect_rows', 'RT_REFLECT_ROWS'),
              @('rt_path', 'REFLECT_ONE_SAMPLE REFLECT PATH_TEST_ROWS', 'rt_reflect_one_rows', 'RT_REFLECT_ONE_ROWS'),
              @('rt_path', 'REFLECT_RESERVOIR PATH_TEST_ROWS', 'rt_reflect_reservoir_rows', 'RT_REFLECT_RESERVOIR_ROWS'),
              @('rt_path', 'REFLECT BACK_FACING_COSINE=0.05f PATH_TEST_ROWS', 'rt_reflect_graze_rows', 'RT_REFLECT_GRAZE_ROWS'),
              @('rt_path', 'REFLECT_ONE_SAMPLE REFLECT BACK_FACING_COSINE=0.05f PATH_TEST_ROWS', 'rt_reflect_one_graze_rows', 'RT_REFLECT_ONE_GRAZE_ROWS'),
              @('rt_path', 'REFLECT_RESERVOIR BACK_FACING_COSINE=0.05f PATH_TEST_ROWS', 'rt_reflect_reservoir_graze_rows', 'RT_REFLECT_RESERVOIR_GRAZE_ROWS'))
# The whole form's twins (REFLECT_WHOLE_FORM, rt_path.hlsli: bit 512's samples as they come, the game's environment,
# NVIDIA's bounded cap) of the two reflection builds, whose own lobe pulls from 0.05 (no graze twins), made on the first request that asks it (rt_d3d12.hpp), so the
# builds above carry none of its code (R-2322 Y13).
foreach ($reflect in @(@('REFLECT', 'rt_reflect'), @('REFLECT_ONE_SAMPLE REFLECT', 'rt_reflect_one'))) {
  foreach ($rows in @(@('', ''), @(' PATH_TEST_ROWS', '_rows'))) {
    $variants += , @('rt_path', "$($reflect[0]) REFLECT_WHOLE_FORM$($rows[0])", "$($reflect[1])_whole$($rows[1])", "$($reflect[1])_whole$($rows[1])".ToUpper())
  }
}
Remove-Item "$out\rt_path_tests.h", "$out\rt_path_tests_omm.h", "$out\rt_path_tests_neeat.h", "$out\rt_path_tests_omm_neeat.h", "$out\rt_reuse_tests.h", "$out\rt_reuse_tests_omm.h" -ErrorAction SilentlyContinue
if ($env:RENODX_TW_REFERENCE_BUILD) {
  $variants += @(@('rt_path', 'REUSE_TESTS', 'rt_path_tests', 'RT_PATH_TESTS'), @('rt_path', 'REUSE_TESTS REUSE', 'rt_reuse_tests', 'RT_REUSE_TESTS'))
}
foreach ($variant in $variants) {
  $defines = $variant[1].Split(' ') | ForEach-Object { '-D', $_ }
  $path_regir = if ($variant[0] -eq 'rt_path') { $regir } else { @() }  # rt_lights_bounce today's (its twin below)
  $compile = if ($variant[0] -eq 'rt_path' -and $defines -notcontains 'REUSE') { 'DxcHits' } else { 'Dxc' }  # the reuse lights no hit
  & $compile -nologo -T cs_6_5 -E main -O3 @defines @path_regir -Fh "$out\$($variant[2]).h" -Vn $variant[3] "$PSScriptRoot\$($variant[0]).cs_6_5.hlsl"
  & $compile -nologo -T cs_6_9 -E main -O3 @defines @path_regir -D OPACITY_MICROMAPS -Fh "$out\$($variant[2])_omm.h" -Vn "$($variant[3])_OMM" "$PSScriptRoot\$($variant[0]).cs_6_5.hlsl"
}
# RENODX_TW_PATH_PROBE_BUILD set: the paths' probe build too (rt_path.hlsli ProbeTexel, tests only; a player's helper has none).
# With RTXDI (the unified mode's builds), its UNIFIED_PT twin rt_path_probe_unified: the probe frame in the mode's GI
# (K-U3's helper streams, ku3_1211: k1h / k1h7 / k1h_ctl run probe frames).
Remove-Item "$out\rt_path_probe.h", "$out\rt_path_probe_omm.h", "$out\rt_path_probe_neeat.h", "$out\rt_path_probe_omm_neeat.h", "$out\rt_path_probe_unified.h", "$out\rt_path_probe_unified_omm.h", "$out\rt_pt_bridge_lab.h", "$out\rt_pt_bridge_lab_omm.h", "$out\rt_pt_bridge_lab_identity.h", "$out\rt_pt_bridge_lab_identity_omm.h" -ErrorAction SilentlyContinue
if ($env:RENODX_TW_PATH_PROBE_BUILD) {
  DxcHits -nologo -T cs_6_5 -E main -O3 @regir -D PATH_PROBE -Fh "$out\rt_path_probe.h" -Vn RT_PATH_PROBE "$PSScriptRoot\rt_path.cs_6_5.hlsl"
  DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D PATH_PROBE -D OPACITY_MICROMAPS -Fh "$out\rt_path_probe_omm.h" -Vn RT_PATH_PROBE_OMM "$PSScriptRoot\rt_path.cs_6_5.hlsl"
  if ($rtxdi_found) {
    Dxc -nologo -T cs_6_5 -E main -O3 @regir -D PATH_PROBE -D UNIFIED_PT -Fh "$out\rt_path_probe_unified.h" -Vn RT_PATH_PROBE_UNIFIED "$PSScriptRoot\rt_path.cs_6_5.hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 @regir -D PATH_PROBE -D UNIFIED_PT -D OPACITY_MICROMAPS -Fh "$out\rt_path_probe_unified_omm.h" -Vn RT_PATH_PROBE_UNIFIED_OMM "$PSScriptRoot\rt_path.cs_6_5.hlsl"
    # U9-0 (b_u3d_1215 3.1): the ReSTIR PT bridge's lab kernel (rt_rtxdi_pt_bridge.hlsli under RTXDI's PT module;
    # K-U9-0: PT_LAB_IDENTITY, the identity hybrid shift). uint16_t: 16-bit types.
    Dxc -nologo -T cs_6_5 -E main -O3 -enable-16bit-types @regir -D PATH_PROBE -D UNIFIED_PT -D PT_LAB_IDENTITY -Fh "$out\rt_pt_bridge_lab_identity.h" -Vn RT_PT_BRIDGE_LAB_IDENTITY "$PSScriptRoot\rt_pt_bridge_lab.hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 -enable-16bit-types @regir -D PATH_PROBE -D UNIFIED_PT -D PT_LAB_IDENTITY -D OPACITY_MICROMAPS -Fh "$out\rt_pt_bridge_lab_identity_omm.h" -Vn RT_PT_BRIDGE_LAB_IDENTITY_OMM "$PSScriptRoot\rt_pt_bridge_lab.hlsl"
  }
}
# The unified path tracing mode's stems (rt_d3d12.hpp UNIFIED_KERNELS): none in a player's helper yet (U1: no mode
# kernel). UNIFIED_PT_CONTROL in RENODX_TW_CONTROL_DEFINES (tests only): its test route, an existing cheap kernel built with
# -D UNIFIED_PT (rt_cache_resolve: no ray query in its DXIL, so no _omm twin), a lab stem outside the player's list.
Remove-Item "$out\rt_unified_control.h" -ErrorAction SilentlyContinue
if (($env:RENODX_TW_CONTROL_DEFINES -split ' ') -contains 'UNIFIED_PT_CONTROL') {
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D UNIFIED_PT -Fh "$out\rt_unified_control.h" -Vn RT_UNIFIED_CONTROL "$PSScriptRoot\rt_cache_resolve.cs_6_5.hlsl"
}
# The unified mode's primary (RTXDI builds: the mode needs its DI; U2's verdict, ATN 12-06 / 12-08 Q25): rt_pt_primary
# (rt_pt_primary.cs_6_5.hlsl; rt_di_initial's pass after it: bridge v34 packs the light surface after the trace) in the
# lights' four permutations (rt_lights_di's), each with its OMM twin.
$pt_lights = @(@('', ''), @('_torch', 'TORCH_IRRADIANCE'), @('_bounce', 'TORCHES_IN_BOUNCE'), @('_bounce_torch', 'TORCHES_IN_BOUNCE TORCH_IRRADIANCE'))
Remove-Item "$out\rt_pt_primary_*.h" -ErrorAction SilentlyContinue
if ($rtxdi_found) {
  $pt_stems = @()
  foreach ($light in $pt_lights) { $pt_stems += , @("rt_pt_primary_a$($light[0])", "LIGHTS_DI $($light[1])") }
  foreach ($pt in $pt_stems) {
    $defines = $pt[1].Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries) | ForEach-Object { '-D', $_ }
    Dxc -nologo -T cs_6_5 -E main -O3 @regir @defines -Fh "$out\$($pt[0]).h" -Vn $pt[0].ToUpper() "$PSScriptRoot\rt_pt_primary.cs_6_5.hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 @regir @defines -D OPACITY_MICROMAPS -Fh "$out\$($pt[0])_omm.h" -Vn "$($pt[0].ToUpper())_OMM" "$PSScriptRoot\rt_pt_primary.cs_6_5.hlsl"
  }
}
# The unified mode's ReSTIR PT module (R-1865): its passes as rt_pt_host.hpp PtPassesOf names them, those that trace rays with
# their OMM twin. PT_NRD: the first pass for NRD, which takes the light's distance too (R-2801). PT_MATCHED: Matched ReSTIR Neighbours' choice and the spatial pass that reads it. The spatial pass's test arm
# is PT_NEIGHBOURS_BY_HISTORY=0 (rt_pt_spatial.hlsl). uint16_t in the bridge's lobes: 16-bit types. PT_MATTE: the frames without the
# shine (PT_LOBES), without its code; the path reuse tests' forms never have it. rt_pt_water: what the water mirrors, in the reflections' request.
$module_passes = @(@('rt_pt_initial', '', 'rt_pt_initial', $true), @('rt_pt_temporal', '', 'rt_pt_temporal', $true), @('rt_pt_spatial', '', 'rt_pt_spatial', $true),
                   @('rt_pt_spatial', 'PT_MATCHED', 'rt_pt_spatial_matched', $true), @('rt_pt_select', 'PT_MATCHED', 'rt_pt_select', $false),
                   @('rt_pt_dupmap', '', 'rt_pt_dupmap', $false), @('rt_pt_dupmap_smooth', '', 'rt_pt_dupmap_smooth', $false), @('rt_pt_final', '', 'rt_pt_final', $true),
                   @('rt_pt_initial', 'PT_NRD', 'rt_pt_initial_nrd', $true), @('rt_pt_initial', 'PT_NRD PT_MATTE', 'rt_pt_initial_nrd_matte', $true),
                   @('rt_pt_initial', 'PT_MATTE', 'rt_pt_initial_matte', $true), @('rt_pt_temporal', 'PT_MATTE', 'rt_pt_temporal_matte', $true),
                   @('rt_pt_spatial', 'PT_MATTE', 'rt_pt_spatial_matte', $true), @('rt_pt_spatial', 'PT_MATCHED PT_MATTE', 'rt_pt_spatial_matched_matte', $true),
                   @('rt_pt_final', 'PT_MATTE', 'rt_pt_final_matte', $true), @('rt_pt_select', 'PT_MATCHED PT_MATTE', 'rt_pt_select_matte', $false),
                   @('rt_pt_water', '', 'rt_pt_water', $true),
                   @('rt_pt_group_tests', '', 'rt_pt_boiling_filter', $false), @('rt_pt_group_tests', 'PT_FIREFLIES', 'rt_pt_firefly_test', $false))
# With a twin whose paths' hits read the game's materials, but for the last pass, whose ray asks only how far; the other two read what the mirrors show in that form (rt_pt_psr.hlsli pt_psr_picture).
$module_materials = @($module_passes | Where-Object { $_[3] -and $_[0] -ne 'rt_pt_final' } | ForEach-Object { $_[2] }) + 'rt_pt_select' + 'rt_pt_dupmap_smooth'
# RENODX_TW_RECORDER_BUILD set: the path reuse forms that tests play against NVIDIA's shipped one too (rt_pt_host.hpp PtReuse; a
# player's helper has none).
$module_tests = @(@('rt_pt_pair_shift', 'PT_PARTNERS=3 PT_MATTE', 'rt_pt_pair_shift', $true), @('rt_pt_pair_spatial', 'PT_PARTNERS=3 PT_MATTE', 'rt_pt_pair_spatial', $false),
                  @('rt_pt_pair_spatial', 'PT_PARTNERS=3 PT_COLOUR PT_MATTE', 'rt_pt_pair_spatial_colour', $false), @('rt_pt_final', 'PT_COLOUR PT_MATTE', 'rt_pt_final_colour', $false),
                  @('rt_pt_truth', '', 'rt_pt_truth', $false))
# And its passes that keep a bounce point as a triangle of its body (rt_body_place.hlsli; RENODX_TW_TEST_PT_BODIES).
foreach ($pass in @(@('rt_pt_initial', '', $true), @('rt_pt_temporal', '', $true), @('rt_pt_spatial', '', $true), @('rt_pt_spatial', 'PT_MATCHED', $true), @('rt_pt_final', '', $true))) {
  $module_tests += , @($pass[0], "PT_BODY_POINTS=$(if ($env:RENODX_TW_TEST_PT_BODY_POINTS) { $env:RENODX_TW_TEST_PT_BODY_POINTS } else { 1 }) $($pass[1])", "$($pass[0])$(if ($pass[1]) { '_matched' })_bodies", $pass[2])
}
foreach ($module in $module_tests) { Remove-Item "$out\$($module[2]).h", "$out\$($module[2])_omm.h" -ErrorAction SilentlyContinue }
if ($env:RENODX_TW_RECORDER_BUILD) { $module_passes += $module_tests }
foreach ($module in $module_passes) { Remove-Item "$out\$($module[2]).h", "$out\$($module[2])_omm.h" -ErrorAction SilentlyContinue }
if ($rtxdi_found) {
  foreach ($module in $module_passes) {
    $defines = $module[1].Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries) | ForEach-Object { '-D', $_ }
    $compile = if ($module_materials -contains $module[2]) { 'DxcMaterials' } else { 'Dxc' }
    # The passes that walk paths are ray generation shaders (rt_d3d12.hpp UnifiedKernel::ray_generation), the others compute.
    $stage = if ($module[0] -in 'rt_pt_initial', 'rt_pt_temporal', 'rt_pt_spatial', 'rt_pt_water') { @('lib', '-D', 'PT_RAYGEN') } else { @('cs', '-E', 'main') }
    $words = $stage[1..($stage.Count - 1)]
    & $compile -nologo -T "$($stage[0])_6_5" @words -O3 -enable-16bit-types @regir -D UNIFIED_PT @defines -Fh "$out\$($module[2]).h" -Vn $module[2].ToUpper() "$PSScriptRoot\$($module[0]).hlsl"
    if ($module[3]) {
      & $compile -nologo -T "$($stage[0])_6_9" @words -O3 -enable-16bit-types @regir -D UNIFIED_PT @defines -D OPACITY_MICROMAPS -Fh "$out\$($module[2])_omm.h" -Vn "$($module[2].ToUpper())_OMM" "$PSScriptRoot\$($module[0]).hlsl"
    }
  }
}
# RENODX_TW_REFERENCE_BUILD set: the reference build's passes too (rt_reference.hlsli, tests only; a player's helper has none).
$reference_passes = @('accumulate', 'census', 'digest', 'group', 'paths', 'reflect', 'state')
foreach ($pass in $reference_passes) { Remove-Item "$out\rt_reference_$pass.h" -ErrorAction SilentlyContinue }
# The passes that trace (paths, reflect) with their DXR 1.2 twins too: they meet the micromapped TLAS (X18).
$reference_traced = @('paths', 'reflect')
foreach ($pass in $reference_traced) { Remove-Item "$out\rt_reference_$($pass)_omm.h" -ErrorAction SilentlyContinue }
if ($env:RENODX_TW_REFERENCE_BUILD) {
  foreach ($pass in $reference_passes) {
    $compile = if ($reference_traced -contains $pass) { 'DxcMaterials' } else { 'Dxc' }
    & $compile -nologo -T cs_6_5 -E main -O3 @regir -D "REF_$($pass.ToUpper())" -Fh "$out\rt_reference_$pass.h" -Vn "RT_REFERENCE_$($pass.ToUpper())" "$PSScriptRoot\rt_reference.cs_6_5.hlsl"
  }
  foreach ($pass in $reference_traced) {
    DxcMaterials -nologo -T cs_6_9 -E main -O3 @regir -D "REF_$($pass.ToUpper())" -D OPACITY_MICROMAPS -Fh "$out\rt_reference_$($pass)_omm.h" -Vn "RT_REFERENCE_$($pass.ToUpper())_OMM" "$PSScriptRoot\rt_reference.cs_6_5.hlsl"
  }
}
# RENODX_TW_RECORDER_BUILD set: the bridge recorder and its player too (rt_d3d12.hpp RENODX_RECORDER, tests only; a released helper has none).
Remove-Item "$out\rt_recorder_build.h", "$out\rt_burn.h", "$out\rt_moments.h", "$out\rt_drop.h", "$out\rt_face_fill.h", "$out\rt_compact_drop.h", "$out\rt_compact_bodies.h", "$out\rt_place_bodies.h", "$out\rt_body_links.h", "$out\rt_material_draws_check.h", "$out\rt_hit_read.h", "$out\rt_hit_read_omm.h", "$out\rt_hit_decoded.h", "$out\rt_hit_decoded_omm.h", "$out\rt_lift.h", "$out\rt_lift_omm.h" -ErrorAction SilentlyContinue
$recorder_include = @()
if ($env:RENODX_TW_RECORDER_BUILD) {
  Set-Content -Path "$out\rt_recorder_build.h" -Value '#pragma once' -Encoding ascii
  # The resident's (rt_serve.h): its burn and moments passes, nlohmann's JSON for its control files.
  Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_burn.h" -Vn RT_BURN "$PSScriptRoot\rt_burn.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_moments.h" -Vn RT_MOMENTS "$PSScriptRoot\rt_moments.hlsl"
  # The drop tool (RENODX_TW_REF_DROP): its pass, and the compact draws' with its distance.
  Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_drop.h" -Vn RT_DROP "$PSScriptRoot\rt_drop.cs_6_5.hlsl"
  # The drawn triangles' normals out of the scene, for a recording without them (RENODX_TW_TEST_FACE_FROM_SCENE).
  Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_face_fill.h" -Vn RT_FACE_FILL "$PSScriptRoot\rt_face_fill.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_hit_read.h" -Vn RT_HIT_READ "$PSScriptRoot\rt_hit_read.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -Fh "$out\rt_hit_read_omm.h" -Vn RT_HIT_READ_OMM "$PSScriptRoot\rt_hit_read.hlsl"
  Dxc -nologo -T cs_6_6 -E main -O3 @regir -D RT_HIT_MATERIALS -Fh "$out\rt_hit_decoded.h" -Vn RT_HIT_DECODED "$PSScriptRoot\rt_hit_decoded.hlsl"
  # Smooth Shadow Edges' lift: its pixels' triangles by a ray of the test's.
  Dxc -nologo -T cs_6_5 -E main -O3 -D TEST_LIFT_BY_RAY -Fh "$out\rt_lift.h" -Vn RT_LIFT "$PSScriptRoot\rt_lift.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 -D TEST_LIFT_BY_RAY -D OPACITY_MICROMAPS -Fh "$out\rt_lift_omm.h" -Vn RT_LIFT_OMM "$PSScriptRoot\rt_lift.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 @regir -D RT_HIT_MATERIALS -D OPACITY_MICROMAPS -Fh "$out\rt_hit_decoded_omm.h" -Vn RT_HIT_DECODED_OMM "$PSScriptRoot\rt_hit_decoded.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -D SCENE_DROP -D COUNT_CUTS -Fh "$out\rt_compact_drop.h" -Vn RT_COMPACT_DROP "$PSScriptRoot\rt_compact.cs_6_5.hlsl"
  # The scene passes that also say which body of last frame is which of this one's (rt_body_map.h), and that table's own.
  Dxc -nologo -T cs_6_5 -E main -O3 -D BODIES -D COUNT_CUTS -Fh "$out\rt_compact_bodies.h" -Vn RT_COMPACT_BODIES "$PSScriptRoot\rt_compact.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -D BODIES -Fh "$out\rt_place_bodies.h" -Vn RT_PLACE_BODIES "$PSScriptRoot\rt_place.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_body_links.h" -Vn RT_BODY_LINKS "$PSScriptRoot\rt_body_links.hlsl"
  # The materials' constants with a count of the blends that change under their mesh and material.
  Dxc -nologo -T cs_6_5 -E main -O3 -D MATERIAL_BLEND_CHECK -Fh "$out\rt_material_draws_check.h" -Vn RT_MATERIAL_DRAWS_CHECK "$PSScriptRoot\rt_material_draws.hlsl"
  $recorder_include = @("-imsvc$root\external\json\single_include")
}
Dxc -nologo -T cs_6_0 -E main -O3 -Fh "$out\fg_ui.h" -Vn FG_UI "$PSScriptRoot\fg_ui.cs_6_0.hlsl"
Dxc -nologo -T cs_6_0 -E main -O3 -D FG_UI_COLOUR -Fh "$out\fg_ui_colour.h" -Vn FG_UI_COLOUR "$PSScriptRoot\fg_ui.cs_6_0.hlsl"
# NVIDIA's SHaRC 1.8.3 (NVIDIA RTX SDKs License, github.com/NVIDIA-RTX/SHARC: its untagged main commit 4e21b585 "v1.8.3";
# 1.6.5 was a release) for SHaRC Radiance Cache: fetched into build\downloads\sharc\extracted\NVIDIA-RTX-SHARC-4e21b585 when
# missing, unmodified with NVIDIA's licence (never committed here), its headers compiled into the paths' SHaRC variants
# (for one ray a texel too, PATH_ONE_SAMPLE), its update and resolve. Without it (not there and not fetched) the build
# fails, as does a SHaRC shader that fails to compile. Older folders there (1.6.5's NVIDIA-RTX-SHARC-0b9f58b) stay for older trees.
$sharc_commit = '4e21b585c33c83d723ca9a1e11bbb1090d145793'
$sharc = Join-Path $root "build\downloads\sharc\extracted\NVIDIA-RTX-SHARC-$($sharc_commit.Substring(0, 8))"
if (-not (Test-Path "$sharc\include\SharcCommon.h")) {
  $sharc_zip = Join-Path $root "build\downloads\sharc\SHARC-$sharc_commit.zip"
  try {
    New-Item -ItemType Directory -Force (Join-Path $root "build\downloads\sharc\extracted") | Out-Null
    Invoke-WebRequest -UseBasicParsing "https://github.com/NVIDIA-RTX/SHARC/archive/$sharc_commit.zip" -OutFile $sharc_zip
    Expand-Archive $sharc_zip (Join-Path $root "build\downloads\sharc\extracted") -Force
    Rename-Item (Join-Path $root "build\downloads\sharc\extracted\SHARC-$sharc_commit") $sharc
  } catch {
    "SHaRC 1.8.3 could not be fetched ($_)"
  }
}
Remove-Item "$out\rt_path_sharc*.h", "$out\rt_sharc_*.h", "$out\rt_reflect*_sharc*.h", "$out\rt_late_path*.h", "$out\rt_late_reflect*.h" -ErrorAction SilentlyContinue
if (Test-Path "$sharc\include\SharcCommon.h") {
  $sharc_version = (Select-String -Path "$sharc\include\SharcCommon.h" -Pattern '#define SHARC_VERSION_(MAJOR|MINOR|BUILD)\s+(\d+)' |
                    ForEach-Object { $_.Matches[0].Groups[2].Value }) -join '.'
  if ($sharc_version -ne '1.8.3') { throw "SHaRC in $sharc is $sharc_version, not 1.8.3" }
  # Shader model 6.6 at least (SHaRC's 64-bit atomics); each shader twice, with micromaps (_omm, 6.9) and without.
  $sharc_flags = @('-nologo', '-E', 'main', '-O3', '-D', 'SHARC', '-enable-16bit-types', '-I', "$sharc\include")
  function DxcSharc($file, $name, $variable) {
    # The resolve lights no hit; an update without the torches at its hits has their materials alone.
    $compile = if ($file -eq 'rt_sharc_resolve') { 'Dxc' } elseif ($args -contains 'PATH_REGIR') { 'DxcHits' } else { 'DxcMaterials' }
    # Its sky and sun are filtered all the same [NV: SharcIntegration.cpp:355].
    $own = if ($file -eq 'rt_sharc_update' -and $compile -ne 'DxcHits') { $firefly } else { @() }
    & $compile @own -T cs_6_6 @sharc_flags @args -Fh "$out\$name.h" -Vn $variable "$PSScriptRoot\$file.hlsl"
    & $compile @own -T cs_6_9 -D OPACITY_MICROMAPS @sharc_flags @args -Fh "$out\${name}_omm.h" -Vn "${variable}_OMM" "$PSScriptRoot\$file.hlsl"
  }
  # Radiance Cache Depth 3 (rt_d3d12.hpp RT_RESTIR_SHARC_DEPTH_3, made on the first request that asks): the update at
  # propagation depth 3 with cache resampling from depth 2, RTXPT 1.9.0's pair [NV: RTXPT Rtxpt\Shaders\Bindings\SharcBindings.hlsli
  # :23-26]; SHaRC's default depth 2 stays rt_sharc_update's [NV: SHARC include\SharcCommon.h:94-99].
  $sharc_depth_3 = 'SHARC_PROPAGATION_DEPTH=3 SHARC_ENABLE_CACHE_RESAMPLING=1 SHARC_RESAMPLING_DEPTH_MIN=2'
  # The reflections that read it: a twin of every build above but the test rows' (rt_d3d12.hpp reflect_sharc_twins_).
  $sharc_reflect = foreach ($reflect in @(@('REFLECT', 'rt_reflect'), @('REFLECT_ONE_SAMPLE REFLECT', 'rt_reflect_one'))) {
    foreach ($graze in @(@('', ''), @(' BACK_FACING_COSINE=0.05f', '_graze'))) {
      foreach ($whole in @(@('', ''), @(' REFLECT_WHOLE_FORM', '_whole'))) {
        if ($graze[0] -and $whole[0]) { continue }
        , @('rt_path.cs_6_5', "SHARC_QUERY=1 $($reflect[0])$($graze[0])$($whole[0])", "$($reflect[1])$($graze[1])$($whole[1])_sharc", "$($reflect[1])$($graze[1])$($whole[1])_sharc".ToUpper())
      }
    }
  }
  $sharc_reflect += @(@('rt_path.cs_6_5', 'SHARC_QUERY=1 REFLECT_RESERVOIR', 'rt_reflect_reservoir_sharc', 'RT_REFLECT_RESERVOIR_SHARC'),
                      @('rt_path.cs_6_5', 'SHARC_QUERY=1 REFLECT_RESERVOIR BACK_FACING_COSINE=0.05f', 'rt_reflect_reservoir_graze_sharc', 'RT_REFLECT_RESERVOIR_GRAZE_SHARC'))
  foreach ($sharc_shader in $sharc_reflect + @(@('rt_path.cs_6_5', 'SHARC_QUERY=1', 'rt_path_sharc', 'RT_PATH_SHARC'), @('rt_path.cs_6_5', 'SHARC_QUERY=1 PATH_ONE_SAMPLE', 'rt_path_sharc_one', 'RT_PATH_SHARC_ONE'),
                              @('rt_path.cs_6_5', 'SHARC_QUERY=1 PATH_ONE_SAMPLE GI_RTXDI', 'rt_path_sharc_gi', 'RT_PATH_SHARC_GI'),
                              @('rt_late_path', 'SHARC_QUERY=1 LATE_SURFACE', 'rt_late_path_sharc', 'RT_LATE_PATH_SHARC'),
                              @('rt_late_reflect', 'SHARC_QUERY=1 LATE_SURFACE REFLECT_WHOLE_FORM', 'rt_late_reflect_sharc', 'RT_LATE_REFLECT_SHARC'),
                              @('rt_sharc_update', 'SHARC_UPDATE=1 SHARC_PROPAGATION_DEPTH=2', 'rt_sharc_update', 'RT_SHARC_UPDATE'),
                              @('rt_sharc_update', "SHARC_UPDATE=1 $sharc_depth_3", 'rt_sharc_update_d3r2', 'RT_SHARC_UPDATE_D3R2'),
                              @('rt_sharc_resolve', '', 'rt_sharc_resolve', 'RT_SHARC_RESOLVE'))) {
    $defines = $sharc_shader[1].Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries) | ForEach-Object { '-D', $_ }
    $sharc_regir = if ($sharc_shader[0] -eq 'rt_sharc_update') { @() } else { $regir }  # the updates without T2 (their twins below)
    DxcSharc $sharc_shader[0] $sharc_shader[2] $sharc_shader[3] @defines @sharc_regir
  }
} else {
  $sdk_missing += "SHaRC 1.8.3 4e21b585 ($sharc)"
}
# RTXDI's builds (old outputs removed first): ReSTIR GI's boiling filter (REUSE_BOIL, rt_path.hlsli BoilTexel) and
# Torch Light in Path-Traced GI's ReGIR build (rt_light_pdf, its LIGHT_POWER_MIPS and LIGHT_POWER_TILES builds, rt_regir_presample), the sky's tiles (rt_sky_tiles), rt_lights'
# twins with its T1 (TORCH_IRRADIANCE) and rt_sharc_update's with its T2 (PATH_REGIR: in rt_sharc_update it took local
# memory from every SHaRC update).
Remove-Item "$out\rt_reuse_boil.h", "$out\rt_gi_*.h", "$out\rt_light_pdf.h", "$out\rt_light_power_*.h", "$out\rt_regir_presample.h", "$out\rt_sky_tiles.h", "$out\rt_smoke_light*.h", "$out\rt_fog_march*.h", "$out\rt_fog_cells_*.h", "$out\rt_lights_torch*.h", "$out\rt_lights_bounce_torch*.h" -ErrorAction SilentlyContinue
if ($rtxdi_found) {
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D REUSE_BOIL -Fh "$out\rt_reuse_boil.h" -Vn RT_REUSE_BOIL "$PSScriptRoot\rt_path.cs_6_5.hlsl"
  # ReSTIR GI in RTXDI's own form (rt_gi_bridge.hlsli): its temporal and spatial passes trace nothing (no micromap twin) but for
  # the ray-traced bias correction.
  foreach ($pass in @('temporal', 'spatial', 'final')) {
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$rtxdi\Include" -Fh "$out\rt_gi_$pass.h" -Vn "RT_GI_$($pass.ToUpper())" "$PSScriptRoot\rt_gi_$pass.hlsl"
  }
  Dxc -nologo -T cs_6_9 -E main -O3 -I "$rtxdi\Include" -D OPACITY_MICROMAPS -Fh "$out\rt_gi_final_omm.h" -Vn RT_GI_FINAL_OMM "$PSScriptRoot\rt_gi_final.hlsl"
  foreach ($pass in @('temporal', 'spatial')) {
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$rtxdi\Include" -D GI_BIAS_RAYTRACED -Fh "$out\rt_gi_${pass}_raytraced.h" -Vn "RT_GI_$($pass.ToUpper())_RAYTRACED" "$PSScriptRoot\rt_gi_$pass.hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 -I "$rtxdi\Include" -D GI_BIAS_RAYTRACED -D OPACITY_MICROMAPS -Fh "$out\rt_gi_${pass}_raytraced_omm.h" -Vn "RT_GI_$($pass.ToUpper())_RAYTRACED_OMM" "$PSScriptRoot\rt_gi_$pass.hlsl"
    # NRD Exact Light's (dlaa_bridge.h RT_SCENE_NRD_EXACT): the shares weighed by RTXDI's ReSTIR PT rule.
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$rtxdi\Include" -D GI_BIAS_RAYTRACED -D GI_EXACT_WEIGHTS -Fh "$out\rt_gi_${pass}_exact.h" -Vn "RT_GI_$($pass.ToUpper())_EXACT" "$PSScriptRoot\rt_gi_$pass.hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 -I "$rtxdi\Include" -D GI_BIAS_RAYTRACED -D GI_EXACT_WEIGHTS -D OPACITY_MICROMAPS -Fh "$out\rt_gi_${pass}_exact_omm.h" -Vn "RT_GI_$($pass.ToUpper())_EXACT_OMM" "$PSScriptRoot\rt_gi_$pass.hlsl"
  }
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -Fh "$out\rt_light_pdf.h" -Vn RT_LIGHT_PDF "$PSScriptRoot\rt_light_pdf.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D LIGHT_POWER_MIPS=0 -Fh "$out\rt_light_power_mips.h" -Vn RT_LIGHT_POWER_MIPS "$PSScriptRoot\rt_light_pdf.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D LIGHT_POWER_MIPS=5 -Fh "$out\rt_light_power_mips_5.h" -Vn RT_LIGHT_POWER_MIPS_5 "$PSScriptRoot\rt_light_pdf.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D LIGHT_POWER_TILES -Fh "$out\rt_light_power_tiles.h" -Vn RT_LIGHT_POWER_TILES "$PSScriptRoot\rt_light_pdf.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -Fh "$out\rt_regir_presample.h" -Vn RT_REGIR_PRESAMPLE "$PSScriptRoot\rt_regir_presample.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -Fh "$out\rt_sky_tiles.h" -Vn RT_SKY_TILES "$PSScriptRoot\rt_sky_tiles.hlsl"
  # Torch light for smoke (bridge v75): the store of light in space, which reads the torches' whole list.
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -Fh "$out\rt_smoke_light.h" -Vn RT_SMOKE_LIGHT "$PSScriptRoot\rt_smoke_light.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 @regir -D OPACITY_MICROMAPS -Fh "$out\rt_smoke_light_omm.h" -Vn RT_SMOKE_LIGHT_OMM "$PSScriptRoot\rt_smoke_light.hlsl"
  # NVIDIA's fog march (bridge v90).
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -Fh "$out\rt_fog_march.h" -Vn RT_FOG_MARCH "$PSScriptRoot\rt_fog_march.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 @regir -D OPACITY_MICROMAPS -Fh "$out\rt_fog_march_omm.h" -Vn RT_FOG_MARCH_OMM "$PSScriptRoot\rt_fog_march.hlsl"
  # Its light cells' four passes (real torches).
  foreach ($pass in 'pick', 'walk', 'last', 'neighbours') {
    Dxc -nologo -T cs_6_5 -E main -O3 @regir -D "FOG_CELLS_$($pass.ToUpper())" -Fh "$out\rt_fog_cells_$pass.h" -Vn "RT_FOG_CELLS_$($pass.ToUpper())" "$PSScriptRoot\rt_fog_cells.hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 @regir -D "FOG_CELLS_$($pass.ToUpper())" -D OPACITY_MICROMAPS -Fh "$out\rt_fog_cells_${pass}_omm.h" -Vn "RT_FOG_CELLS_$($pass.ToUpper())_OMM" "$PSScriptRoot\rt_fog_cells.hlsl"
  }
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D TORCH_IRRADIANCE -Fh "$out\rt_lights_torch.h" -Vn RT_LIGHTS_TORCH "$PSScriptRoot\rt_lights.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 @regir -D TORCH_IRRADIANCE -D OPACITY_MICROMAPS -Fh "$out\rt_lights_torch_omm.h" -Vn RT_LIGHTS_TORCH_OMM "$PSScriptRoot\rt_lights.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D TORCH_IRRADIANCE -D TORCHES_IN_BOUNCE -Fh "$out\rt_lights_bounce_torch.h" -Vn RT_LIGHTS_BOUNCE_TORCH "$PSScriptRoot\rt_lights.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 @regir -D TORCH_IRRADIANCE -D TORCHES_IN_BOUNCE -D OPACITY_MICROMAPS -Fh "$out\rt_lights_bounce_torch_omm.h" -Vn RT_LIGHTS_BOUNCE_TORCH_OMM "$PSScriptRoot\rt_lights.cs_6_5.hlsl"
  if ($sharc_flags) {
    DxcSharc rt_sharc_update rt_sharc_update_regir RT_SHARC_UPDATE_REGIR -D SHARC_UPDATE=1 -D SHARC_PROPAGATION_DEPTH=2 @regir -D RTXPT_SKIP_NEEAT_FEEDBACK=1 -D RTXPT_NEE_FULL_SAMPLE_COUNT=1
    $depth_3_defines = $sharc_depth_3.Split(' ') | ForEach-Object { '-D', $_ }
    DxcSharc rt_sharc_update rt_sharc_update_d3r2_regir RT_SHARC_UPDATE_D3R2_REGIR -D SHARC_UPDATE=1 @depth_3_defines @regir -D RTXPT_SKIP_NEEAT_FEEDBACK=1 -D RTXPT_NEE_FULL_SAMPLE_COUNT=1
  }
}
# Matched ReSTIR Neighbours' reuse (REUSE_COMPATIBLE, PT DI step 5's G5: RTXDI's compatibility score; its PT header's
# uncalled selection pass gets its surface read and buffer name from rt_path.hlsli) and its Balanced ReSTIR Light Raytraced twin.
$compatible = @(@('REUSE_COMPATIBLE REUSE', 'rt_reuse_compatible', 'RT_REUSE_COMPATIBLE'),
                @('REUSE_BALANCED_RAYTRACED REUSE_COMPATIBLE REUSE', 'rt_reuse_compatible_balanced_raytraced', 'RT_REUSE_COMPATIBLE_BALANCED_RAYTRACED'))
foreach ($variant in $compatible) {
  Remove-Item "$out\$($variant[1]).h", "$out\$($variant[1])_omm.h" -ErrorAction SilentlyContinue
  if (-not $rtxdi_found) { continue }
  $defines = $variant[0].Split(' ') | ForEach-Object { '-D', $_ }
  Dxc -nologo -T cs_6_5 -E main -O3 @defines @regir -Fh "$out\$($variant[1]).h" -Vn $variant[2] "$PSScriptRoot\rt_path.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 @defines @regir -D OPACITY_MICROMAPS -Fh "$out\$($variant[1])_omm.h" -Vn "$($variant[2])_OMM" "$PSScriptRoot\rt_path.cs_6_5.hlsl"
}
# The unified mode's GI stream (unified_pt.md U3, A8.2; rt_d3d12.hpp UNIFIED_KERNELS after the primary's): -D UNIFIED_PT
# twins of the GI kernels the mode can pick (the paths, their one ray a texel, the reuse and its Lean / Near /
# Matched builds, each with its OMM twin; the boiling filter, which traces nothing). No twins of Balanced Raytraced (the mode's
# reuse traces both ways either way, rt_path.hlsli REUSE_SUSPECTS: the same bytes, R-1895) or of
# rt_reuse_lights* (Torch and Fire Light in the Light Bounce: the hybrid's GI runs those frames), SHaRC's, SER's or the
# tests' (U3's optional pairs, not built yet). RTXDI builds, as the mode's primary. Part 1's twins were byte-equal
# to the hybrid's but the boil's (R-1796 NIT 8); part 2's UNIFIED_PT blocks differ where they compile in: the path twins'
# items 3 (temporal and B6 cuts), 5, 6, 9; the reuse twins' 3 (spatial cuts) and 4; both 10 and R-1812 (RTXDI GI Basic,
# rt_path.hlsli UNIFIED_BIAS_BASIC). Item 2
# is in every build (x 1 folds in the hybrid's: the H gate holds it byte-equal).
$unified_gi = @(@('', 'rt_path_unified'), @('PATH_ONE_SAMPLE', 'rt_path_one_unified'), @('REUSE', 'rt_reuse_unified'),
                @('REUSE_LEAN REUSE', 'rt_reuse_lean_unified'), @('REUSE_NEAR REUSE', 'rt_reuse_near_unified'),
                @('REUSE_COMPATIBLE REUSE', 'rt_reuse_compatible_unified'))
Remove-Item "$out\rt_path_unified*.h", "$out\rt_path_one_unified*.h", "$out\rt_reuse_*unified*.h" -ErrorAction SilentlyContinue
if ($rtxdi_found) {
  foreach ($gi in $unified_gi) {
    $defines = "UNIFIED_PT $($gi[0])".Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries) | ForEach-Object { '-D', $_ }
    Dxc -nologo -T cs_6_5 -E main -O3 @defines @regir -Fh "$out\$($gi[1]).h" -Vn $gi[1].ToUpper() "$PSScriptRoot\rt_path.cs_6_5.hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 @defines @regir -D OPACITY_MICROMAPS -Fh "$out\$($gi[1])_omm.h" -Vn "$($gi[1].ToUpper())_OMM" "$PSScriptRoot\rt_path.cs_6_5.hlsl"
  }
  Dxc -nologo -T cs_6_5 -E main -O3 @regir -D UNIFIED_PT -D REUSE_BOIL -Fh "$out\rt_reuse_boil_unified.h" -Vn RT_REUSE_BOIL_UNIFIED "$PSScriptRoot\rt_path.cs_6_5.hlsl"
}
# Path-Traced Torch Light (PT DI step 4c): rt_lights' LIGHTS_DI build (the tiles' members, the DI pixels' words), its
# twin with T1 (rt_lights_di_torch), both with Torch and Fire Shadows from the Light Bounce (rt_lights_di_bounce,
# rt_lights_di_bounce_torch), and the DI passes (PATH_DI: rt_di_initial, rt_di_temporal, rt_di_spatial, rt_di_shade),
# each with its OMM twin. The passes' files are plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl here,
# without RTXDI's include path (rt_path_ser.lib_6_9.hlsl's way). The initial samples' and the reuse passes' rays are RTXDI's
# conservative ones, the shading's exact (DI_CONSERVATIVE, rt_di_surface.hlsli) [NV: RTXDI FullSample
# RtxdiApplicationBridge\RAB_VisibilityTest.hlsli:37, :82]. rt_di_shade_pair (DI_PAIR): the shading for NVIDIA's NRD, the
# light in two parts without the material's colours (R-2412). rt_di_shade_parts (DI_PARTS): the finished light in two parts for the addon (R-3372). rt_di_gradient: how much the torches' light changed, for its history
# confidence (R-2760; rt_di_confidence.hlsl, with NRD's builds below). rt_late_torches (LATE_SURFACE): the torches on the solid things the
# game draws forward over its finished light (R-3372).
$di_builds = @(@('rt_lights.cs_6_5', 'LIGHTS_DI', 'rt_lights_di', 'RT_LIGHTS_DI'), @('rt_lights.cs_6_5', 'LIGHTS_DI TORCH_IRRADIANCE', 'rt_lights_di_torch', 'RT_LIGHTS_DI_TORCH'),
               @('rt_lights.cs_6_5', 'LIGHTS_DI TORCHES_IN_BOUNCE', 'rt_lights_di_bounce', 'RT_LIGHTS_DI_BOUNCE'),
               @('rt_lights.cs_6_5', 'LIGHTS_DI TORCHES_IN_BOUNCE TORCH_IRRADIANCE', 'rt_lights_di_bounce_torch', 'RT_LIGHTS_DI_BOUNCE_TORCH'),
               @('rt_di_initial', 'PATH_DI DI_CONSERVATIVE', 'rt_di_initial', 'RT_DI_INITIAL'),
               @('rt_di_temporal', 'PATH_DI DI_CONSERVATIVE', 'rt_di_temporal', 'RT_DI_TEMPORAL'),
               @('rt_di_spatial', 'PATH_DI DI_CONSERVATIVE', 'rt_di_spatial', 'RT_DI_SPATIAL'),
               @('rt_di_shade', 'PATH_DI', 'rt_di_shade', 'RT_DI_SHADE'),
               @('rt_di_shade', 'PATH_DI DI_PAIR', 'rt_di_shade_pair', 'RT_DI_SHADE_PAIR'),
               @('rt_di_shade', 'PATH_DI DI_PARTS', 'rt_di_shade_parts', 'RT_DI_SHADE_PARTS'),
               @('rt_di_gradient', 'PATH_DI DI_PAIR', 'rt_di_gradient', 'RT_DI_GRADIENT'),
               @('rt_late_torches', 'PATH_DI LATE_SURFACE', 'rt_late_torches', 'RT_LATE_TORCHES'))
foreach ($di in $di_builds) { Remove-Item "$out\$($di[2]).h", "$out\$($di[2])_omm.h" -ErrorAction SilentlyContinue }
if ($rtxdi_found) {
  foreach ($di in $di_builds) {
    $defines = $di[1].Split(' ') | ForEach-Object { '-D', $_ }
    Dxc -nologo -T cs_6_5 -E main -O3 @regir @defines -Fh "$out\$($di[2]).h" -Vn $di[3] "$PSScriptRoot\$($di[0]).hlsl"
    Dxc -nologo -T cs_6_9 -E main -O3 @regir @defines -D OPACITY_MICROMAPS -Fh "$out\$($di[2])_omm.h" -Vn "$($di[3])_OMM" "$PSScriptRoot\$($di[0]).hlsl"
  }
}
# NVIDIA's adaptive light sampling (NEE-AT) for the torches: RTXPT 1.9.0 (github.com/NVIDIA-RTX/RTXPT: commit
# 303b408a, its Rtxpt\Shaders) and the Donut commit it pins (e50042f4, its include folder), both unmodified in build\downloads with
# their licences (NVIDIA RTX SDKs License; MIT), never committed here. NVIDIA's own passes (its LightsBaker.hlsl, one build an
# entry point, its default defines), the late passes' inputs (rt_neeat_inputs) and the pass that picks (rt_neeat_first, rt_neeat.hlsli's
# Build: torches looked at and rays compiled in, a build for each pair of rt_neeat_host.hpp NEEAT_PICKS; rt_neeat_late, LATE_SURFACE: on the
# solid things drawn forward, the pair and the lists' size from the request's constants). The first surfaces and the three
# passes that read the size of the tiles' lists have a build for each of NVIDIA's (rt_neeat_host.hpp NEEAT_LIST_SIZES; no name: Low). Without
# them, or with another version of a file read here, the build fails (checked above, where the paths' builds get them: $neeat_paths).
Remove-Item "$out\rt_neeat_*.h", "$out\RTXPT_LICENSE.txt" -ErrorAction SilentlyContinue
$neeat_include = @()
if ($neeat_found) {
  $neeat_include = @("-imsvc$rtxpt\Rtxpt\Shaders")
  Copy-Item "$rtxpt\LICENSE.txt" "$out\RTXPT_LICENSE.txt" -Force -ErrorAction Stop
  foreach ($entry in 'ResetLightProxyCounters', 'ResetPastToCurrentHistory', 'ComputeWeights', 'ComputeProxyCounts', 'ComputeProxyBaselineOffsets', 'CreateProxyJobs',
                     'ExecuteProxyJobs', 'ClearFeedbackHistory', 'ProcessFeedbackHistoryPreFilterA', 'ProcessFeedbackHistoryPreFilterB', 'ProcessFeedbackHistoryP0',
                     'ProcessFeedbackHistoryP1a', 'ProcessFeedbackHistoryP1b', 'ProcessFeedbackHistoryP2', 'ProcessFeedbackHistoryP3') {
    $sizes = if ($entry -in 'ProcessFeedbackHistoryP1b', 'ProcessFeedbackHistoryP2', 'ProcessFeedbackHistoryP3') { '', '_high', '_ultra' } else { , '' }
    for ($size = 0; $size -lt $sizes.Count; ++$size) {
      $name = "rt_neeat_$entry$($sizes[$size])"
      Dxc -nologo -T cs_6_5 -E $entry -O3 -Zsb -enable-16bit-types -D RTXPT_SHADER_DEBUG=0 -D NEEAT_QUALITY_PRESET=$size -D TARGET_D3D12 -I "$donut\include" -Fh "$out\$name.h" -Vn $name.ToUpper() "$rtxpt\Rtxpt\Shaders\Libraries\LightsBaker\LightsBaker.hlsl"
    }
  }
  Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_neeat_inputs.h" -Vn RT_NEEAT_INPUTS "$PSScriptRoot\rt_neeat_inputs.hlsl"
  foreach ($picks in @(@(3, 2), @(5, 1), @(3, 1))) {
    foreach ($size in 0, 1, 2) {
      $name = "rt_neeat_first_$($picks[0])_$($picks[1])$(('', '_high', '_ultra')[$size])"
      $defines = @('-D', 'TARGET_D3D12', '-D', 'PATH_DI', '-D', "RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT=$($picks[0])", '-D', "RTXPT_NEE_FULL_SAMPLE_COUNT=$($picks[1])", '-D', "NEEAT_QUALITY_PRESET=$size", '-I', "$rtxpt\Rtxpt\Shaders")
      Dxc -nologo -T cs_6_5 -E main -O3 @regir @defines -Fh "$out\$name.h" -Vn $name.ToUpper() "$PSScriptRoot\rt_neeat_first.hlsl"
      Dxc -nologo -T cs_6_9 -E main -O3 @regir @defines -D OPACITY_MICROMAPS -Fh "$out\${name}_omm.h" -Vn "$($name.ToUpper())_OMM" "$PSScriptRoot\rt_neeat_first.hlsl"
      # The same picks with the light in two parts (DI_PARTS).
      Dxc -nologo -T cs_6_5 -E main -O3 @regir @defines -D DI_PARTS -Fh "$out\${name}_parts.h" -Vn "$($name.ToUpper())_PARTS" "$PSScriptRoot\rt_neeat_first.hlsl"
      Dxc -nologo -T cs_6_9 -E main -O3 @regir @defines -D DI_PARTS -D OPACITY_MICROMAPS -Fh "$out\${name}_parts_omm.h" -Vn "$($name.ToUpper())_PARTS_OMM" "$PSScriptRoot\rt_neeat_first.hlsl"
    }
  }
  $defines = @('-D', 'TARGET_D3D12', '-D', 'PATH_DI', '-D', 'LATE_SURFACE', '-I', "$rtxpt\Rtxpt\Shaders")
  Dxc -nologo -T cs_6_5 -E main -O3 @regir @defines -Fh "$out\rt_neeat_late.h" -Vn RT_NEEAT_LATE "$PSScriptRoot\rt_neeat_first.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 @regir @defines -D OPACITY_MICROMAPS -Fh "$out\rt_neeat_late_omm.h" -Vn RT_NEEAT_LATE_OMM "$PSScriptRoot\rt_neeat_first.hlsl"
}
# The reference build's RTXDI GI contest (RENODX_TW_REUSE_RTXDI; rt_path.hlsli RtxdiPackTexel, ReuseTexel with REUSE_RTXDI)
# and the boiling filter's whole plant (RENODX_TW_REUSE_BOIL_PLANT's hybrid build, rt_path.hlsli BOIL_PLANT_WHOLE) with
# its forced-empty control (RENODX_TW_REUSE_BOIL_PLANT_EMPTY, BOIL_PLANT_EMPTY), the kept plant (RENODX_TW_REUSE_BOIL_PLANT_KEEP,
# BOIL_PLANT_KEEP) with its control, and the unified mode's twins of the four (-D UNIFIED_PT, *_unified_plant*).
Remove-Item "$out\rt_reuse_rtxdi_pack.h", "$out\rt_reuse_rtxdi.h", "$out\rt_reuse_rtxdi_omm.h", "$out\rt_reuse_boil_plant*.h" -ErrorAction SilentlyContinue
if ($rtxdi_found -and $env:RENODX_TW_REFERENCE_BUILD) {
  foreach ($mode in @(@('', 'rt_reuse_boil_plant'), @('UNIFIED_PT', 'rt_reuse_boil_unified_plant'))) {
    foreach ($plant in @(@('', ''), @('BOIL_PLANT_EMPTY', '_empty'), @('BOIL_PLANT_KEEP', '_keep'), @('BOIL_PLANT_KEEP BOIL_PLANT_EMPTY', '_keep_empty'))) {
      $defines = "$($mode[0]) REUSE_BOIL BOIL_PLANT_WHOLE $($plant[0])".Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries) | ForEach-Object { '-D', $_ }
      $name = "$($mode[1])$($plant[1])"
      Dxc -nologo -T cs_6_5 -E main -O3 @regir @defines -Fh "$out\$name.h" -Vn $name.ToUpper() "$PSScriptRoot\rt_path.cs_6_5.hlsl"
    }
  }
  Dxc -nologo -T cs_6_5 -E main -O3 -D REUSE_RTXDI_PACK -I "$rtxdi\Include" -Fh "$out\rt_reuse_rtxdi_pack.h" -Vn RT_REUSE_RTXDI_PACK "$PSScriptRoot\rt_path.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -D REUSE -D REUSE_TESTS -D REUSE_RTXDI -I "$rtxdi\Include" -Fh "$out\rt_reuse_rtxdi.h" -Vn RT_REUSE_RTXDI "$PSScriptRoot\rt_path.cs_6_5.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 -D REUSE -D REUSE_TESTS -D REUSE_RTXDI -D OPACITY_MICROMAPS -I "$rtxdi\Include" -Fh "$out\rt_reuse_rtxdi_omm.h" -Vn RT_REUSE_RTXDI_OMM "$PSScriptRoot\rt_path.cs_6_5.hlsl"
}
# Late light (R-2409): rt_trace's sun part from the surfaces the game draws over its finished sun light, in the two builds the ground's
# sun has.
foreach ($build in @(@('', @()), @('_nearest', @('-D', 'NRD_AO_HIT_DISTANCE')))) {
  $own = $build[1]
  Dxc -nologo -T cs_6_5 -E main -O3 -D LATE_SURFACE @own -Fh "$out\rt_late_sun$($build[0]).h" -Vn "RT_LATE_SUN$($build[0].ToUpper())" "$PSScriptRoot\rt_late_sun.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 -D LATE_SURFACE -D OPACITY_MICROMAPS @own -Fh "$out\rt_late_sun$($build[0])_omm.h" -Vn "RT_LATE_SUN$($build[0].ToUpper())_OMM" "$PSScriptRoot\rt_late_sun.hlsl"
}
# The Light Bounce's paths from the solid ones of those surfaces (bridge v111); their SHaRC build stands with the ground's above.
DxcHits -nologo -T cs_6_5 -E main -O3 @regir -D LATE_SURFACE -Fh "$out\rt_late_path.h" -Vn RT_LATE_PATH "$PSScriptRoot\rt_late_path.hlsl"
DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D LATE_SURFACE -D OPACITY_MICROMAPS -Fh "$out\rt_late_path_omm.h" -Vn RT_LATE_PATH_OMM "$PSScriptRoot\rt_late_path.hlsl"
# And what they reflect (bridge v113), in the whole form alone.
DxcHits -nologo -T cs_6_5 -E main -O3 @regir -D LATE_SURFACE -D REFLECT_WHOLE_FORM -Fh "$out\rt_late_reflect.h" -Vn RT_LATE_REFLECT "$PSScriptRoot\rt_late_reflect.hlsl"
DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D LATE_SURFACE -D REFLECT_WHOLE_FORM -D OPACITY_MICROMAPS -Fh "$out\rt_late_reflect_omm.h" -Vn RT_LATE_REFLECT_OMM "$PSScriptRoot\rt_late_reflect.hlsl"
foreach ($shader in @(@('rt_scene_data', 'RT_SCENE_DATA'), @('rt_compact', 'RT_COMPACT'), @('rt_place', 'RT_PLACE'), @('rt_kept_boxes', 'RT_KEPT_BOXES'), @('rt_smoke_boxes', 'RT_SMOKE_BOXES'),
                      @('rt_omm_uvs', 'RT_OMM_UVS'), @('rt_omm_mask', 'RT_OMM_MASK'), @('rt_sway', 'RT_SWAY'), @('rt_probe', 'RT_PROBE'))) {
  $counts = if ($env:RENODX_TW_RECORDER_BUILD -and $shader[0] -eq 'rt_compact') { @('-D', 'COUNT_CUTS') } else { @() }
  Dxc -nologo -T cs_6_5 -E main -O3 @counts -Fh "$out\$($shader[0]).h" -Vn $shader[1] "$PSScriptRoot\$($shader[0]).cs_6_5.hlsl"
}
# The draws' materials (rt_hit_material_data.hpp): their constants, rt_place with the placed ones' entries and rt_scene_data with those of what moves.
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_material_draws.h" -Vn RT_MATERIAL_DRAWS "$PSScriptRoot\rt_material_draws.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -D RT_HIT_MATERIALS -Fh "$out\rt_place_materials.h" -Vn RT_PLACE_MATERIALS "$PSScriptRoot\rt_place.cs_6_5.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -D RT_HIT_MATERIALS -Fh "$out\rt_scene_data_materials.h" -Vn RT_SCENE_DATA_MATERIALS "$PSScriptRoot\rt_scene_data.cs_6_5.hlsl"
# A plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl here.
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_tlas_instances.h" -Vn RT_TLAS_INSTANCES "$PSScriptRoot\rt_tlas_instances.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 -Fh "$out\rt_cards.h" -Vn RT_CARDS "$PSScriptRoot\rt_cards.hlsl"
foreach ($shader in @(@('rt_cache_fill', 'RT_CACHE_FILL'), @('rt_cache_resolve', 'RT_CACHE_RESOLVE'), @('rt_reflect_filter', 'RT_REFLECT_FILTER'))) {
  $compile = if ($shader[0] -eq 'rt_cache_fill') { 'DxcHits' } else { 'Dxc' }
  & $compile -nologo -T cs_6_5 -E main -O3 @regir -Fh "$out\$($shader[0]).h" -Vn $shader[1] "$PSScriptRoot\$($shader[0]).cs_6_5.hlsl"
}
# The fill without the cells' light (rt_d3d12.hpp screen_light): it picks no torch and asks no ray, so neither _neeat nor _omm twin.
Dxc -nologo -T cs_6_5 -E main -O3 @regir -D CACHE_BASES_ONLY -Fh "$out\rt_cache_bases.h" -Vn RT_CACHE_BASES "$PSScriptRoot\rt_cache_fill.cs_6_5.hlsl"
# The filter's whole-form twin (REFLECT_WHOLE_FORM: its specular occlusion into the R16_FLOAT one too, StoreOpen), for an
# add-on whose occlusion is that format (the environment's); the build above keeps the R8_UNORM store alone (R-2322 Y13).
Dxc -nologo -T cs_6_5 -E main -O3 @regir -D REFLECT_WHOLE_FORM -Fh "$out\rt_reflect_filter_whole.h" -Vn RT_REFLECT_FILTER_WHOLE "$PSScriptRoot\rt_reflect_filter.cs_6_5.hlsl"
Dxc -nologo -T cs_6_5 -E main -O3 @regir -D REFLECT_WHOLE_FORM -Fh "$out\rt_reflect_normal.h" -Vn RT_REFLECT_NORMAL "$PSScriptRoot\rt_reflect_normal.cs_6_5.hlsl"
# The sky's map (rt_env.hlsli, R-2383): its bake's passes and RTXPT's BC6U encoder at its default, "Fast".
Dxc -nologo -T cs_6_5 -E FitMain -O3 -Fh "$out\rt_env_fit.h" -Vn RT_ENV_FIT "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E PictureHashMain -O3 -Fh "$out\rt_env_picture_hash.h" -Vn RT_ENV_PICTURE_HASH "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E PictureMain -O3 -Fh "$out\rt_env_picture.h" -Vn RT_ENV_PICTURE "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E PictureFitMain -O3 -Fh "$out\rt_env_picture_fit.h" -Vn RT_ENV_PICTURE_FIT "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E BaseMain -O3 -Fh "$out\rt_env_base.h" -Vn RT_ENV_BASE "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E MipMain -O3 -Fh "$out\rt_env_mip.h" -Vn RT_ENV_MIP "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E ImportanceMain -O3 -Fh "$out\rt_env_importance.h" -Vn RT_ENV_IMPORTANCE "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E ImportanceMipMain -O3 -Fh "$out\rt_env_importance_mip.h" -Vn RT_ENV_IMPORTANCE_MIP "$PSScriptRoot\rt_env_bake.hlsl"
Dxc -nologo -T cs_6_5 -E CSMain -O3 -D QUALITY=0 -Fh "$out\rt_env_blocks.h" -Vn RT_ENV_BLOCKS "$PSScriptRoot\bc6u_compress.hlsl"
# rt_cache_fill's ray queries (SeenDiffuseLight's rays) meet the micromapped TLAS: its DXR 1.2 twin (without
# RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS a query that meets an OMM is undefined, D3D12 Raytracing spec "Opacity micromaps and
# TraceRayInline"). rt_cache_resolve and rt_reflect_filter trace nothing (no ray query in their DXIL): no twin.
DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D OPACITY_MICROMAPS -Fh "$out\rt_cache_fill_omm.h" -Vn RT_CACHE_FILL_OMM "$PSScriptRoot\rt_cache_fill.cs_6_5.hlsl"
# So does the first-hit probe (RENODX_TW_PROBE, tests).
Dxc -nologo -T cs_6_9 -E main -O3 -D OPACITY_MICROMAPS -Fh "$out\rt_probe_omm.h" -Vn RT_PROBE_OMM "$PSScriptRoot\rt_probe.cs_6_5.hlsl"
# NVIDIA's NVAPI R620 (MIT, github.com/NVIDIA/nvapi main commit 51e5aae4, "R620-Developer SDK") for RTX Mega Geometry
# when it sits in build\downloads\nvapi (else the build fails).
$nvapi = Join-Path $root "build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e"
$nvapi_include = @()
$nvapi_library = @()
if (Test-Path "$nvapi\nvapi.h") {
  $nvapi_include = @("-imsvc$nvapi")
  $nvapi_library = @("$nvapi\amd64\nvapi64.lib")
} else {
  $sdk_missing += "NVAPI R620 51e5aae4 ($nvapi)"
}
# NVIDIA's Opacity Micro-Map SDK 1.12.0 (NVIDIA RTX SDKs License, github.com/NVIDIA-RTX/Omm: its untagged main commit
# b485825a, built from source as Release with OMM_ENABLE_PRECOMPILED_SHADERS_DXIL on and SPIR-V off; 1.12 has the CPU
# Wrap fix for negative UVs on non-power-of-two textures) for the leaves' micromaps when it sits in
# build\downloads\omm\extracted (bin\omm-lib.dll, include\omm.h); its omm-lib.dll (loaded at run time) ships next to the
# helper (else the build fails).
$omm = Join-Path $root "build\downloads\omm\extracted"
$omm_include = @()
if (Test-Path "$omm\include\omm.h") {
  $omm_include = @("-imsvc$omm\include")
  Copy-Item "$omm\bin\omm-lib.dll" $out -Force -ErrorAction Stop
} else {
  $sdk_missing += "Opacity Micro-Map SDK 1.12.0 ($omm)"
}
# NVIDIA's Nsight Aftermath SDK 2026.3 (NVIDIA SDK License with its Aftermath supplement: its DLL may ship with its
# LICENSE, its headers and docs may not; never committed here) for RENODX_TW_AFTERMATH's GPU crash dumps (R-114, a dev
# switch) when it sits in build\downloads\aftermath\2026.3.26197.2318 (a copy of Nsight Graphics 2026.4's
# SDKs\NsightAftermathSDK\2026.3.26197.2318): its headers, and its GFSDK_Aftermath_Lib.x64.dll (loaded only with the
# switch on) with that LICENSE as NSIGHT_AFTERMATH_LICENSE.txt next to the helper. Without it the build fails.
$aftermath = Join-Path $root "build\downloads\aftermath\2026.3.26197.2318"
$aftermath_include = @()
if (Test-Path "$aftermath\include\GFSDK_Aftermath.h") {
  $aftermath_include = @("-imsvc$aftermath\include")
  Copy-Item "$aftermath\lib\x64\GFSDK_Aftermath_Lib.x64.dll" $out -Force -ErrorAction Stop
  Copy-Item "$aftermath\LICENSE" "$out\NSIGHT_AFTERMATH_LICENSE.txt" -Force -ErrorAction Stop
} else {
  $sdk_missing += "Nsight Aftermath SDK 2026.3.26197.2318 ($aftermath)"
}
# AMD's FSR SDK (github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK: tag v2.4.0) when it sits in build\downloads\fsr\extracted:
# loaded at run time, its DLLs next to the helper (else the build fails). Its Kits\FidelityFX\docs\license.md
# names the files under MIT (its notice ships with them), among them the signedbin DLLs used here and the api, upscalers,
# framegeneration and denoisers include headers; the files it does not name are under AMD's binary-only licence (no reverse engineering).
$fsr = Join-Path $root "build\downloads\fsr\extracted\FidelityFX-SDK-2.4.0\Kits\FidelityFX"
$fsr_include = @()
$fsr_dlls = 'loader', 'upscaler', 'framegeneration', 'denoiser' | ForEach-Object { "$fsr\signedbin\amd_fidelityfx_$($_)_dx12.dll" }
if ((Test-Path "$fsr\api\include\ffx_api.h") -and (Test-Path "$fsr\denoisers\include\ffx_denoiser.h") -and ((Test-Path $fsr_dlls) -notcontains $false)) {
  $fsr_include = @("-imsvc$fsr\api\include", "-imsvc$fsr\upscalers\include", "-imsvc$fsr\framegeneration\include", "-imsvc$fsr\denoisers\include")
  Copy-Item $fsr_dlls $out -Force -ErrorAction Stop
} else {
  $sdk_missing += "FSR SDK 2.4.0, ffx_api.h, ffx_denoiser.h and its four signedbin DLLs ($fsr)"
}
# Intel's XeSS SDK (Intel Simplified Software License, github.com/intel/xess: its 3.0.2 release) when it sits in
# build\downloads\xess\extracted: loaded at run time, its libxess.dll, libxess_fg.dll and libxell.dll next to the helper
# (else the build fails).
$xess = Join-Path $root "build\downloads\xess\extracted"
$xess_include = @()
$xess_dlls = 'libxess', 'libxess_fg', 'libxell' | ForEach-Object { "$xess\bin\$_.dll" }
if ((Test-Path "$xess\inc\xess\xess_d3d12.h") -and ((Test-Path $xess_dlls) -notcontains $false)) {
  $xess_include = @("-imsvc$xess\inc")
  Copy-Item $xess_dlls $out -Force -ErrorAction Stop
} else {
  $sdk_missing += "XeSS SDK 3.0.2, xess_d3d12.h and its three DLLs ($xess)"
}
# NVIDIA's NRD (NVIDIA RTX SDKs License, github.com/NVIDIA-RTX/NRD: v4.18.1, commit 8f54396 + the four lines of
# 94d2fa2 (our report 119), source only) for the Denoiser setting when it sits built in build\downloads\nrd\NRD_94d2fa2: git clone, git
# checkout 8f54396, `any( uv != mirrorUv )` to `any( uv != saturate( uv ) )` in Shaders (4 places), then cmake
# -S . -B _Build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_C_COMPILER=clang-cl
# -DCMAKE_CXX_FLAGS=-mssse3 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DNRD_STATIC_LIBRARY=ON
# -DNRD_EMBEDS_SPIRV_SHADERS=OFF -DNRD_EMBEDS_DXBC_SHADERS=OFF -DSHADERMAKE_FXC_PATH=<fxc.exe>
# -DNRD_SUPPORTS_CHECKERBOARD=ON -DNRD_SUPPORTS_HISTORY_CONFIDENCE=ON -DNRD_SUPPORTS_DISOCCLUSION_THRESHOLD_MIX=OFF,
# cmake --build _Build --target NRD. The one off is NVIDIA's own switch (its README: "prefer to disable unused
# functionality to increase performance") for what the helper never asks:
# CommonSettings::isDisocclusionThresholdMixAvailable false (no IN_DISOCCLUSION_THRESHOLD_MIX). Anti-firefly
# (REBLUR's default, used) and quad intrinsics stay in. RENODX_TW_NRD_PERFORMANCE_BUILD set:
# build\downloads\nrd\NRD_94d2fa2_perf, the same plus -DREBLUR_PERFORMANCE_MODE=ON (NVIDIA:
# "better performance and worse image quality"; every REBLUR: AO, Light Bounce, reflections; tests only until ATN picks
# it). Its library goes into the helper (else the build fails).
$nrd = Join-Path $root "build\downloads\nrd\$(if ($env:RENODX_TW_NRD_PERFORMANCE_BUILD) { 'NRD_94d2fa2_perf' } else { 'NRD_94d2fa2' })"
$nrd_include = @()
$nrd_library = @()
$nrd_defines = @()
$nrd_signals = @('SUN', 'AMBIENT', 'BOUNCE', 'REFLECT', 'REFLECT_OCCLUSION')
foreach ($signal in $nrd_signals) { Remove-Item "$out\rt_nrd_front_$signal.h", "$out\rt_nrd_finish_$signal.h" -ErrorAction SilentlyContinue }
Remove-Item "$out\rt_di_confidence_*.h" -ErrorAction SilentlyContinue
Remove-Item "$out\rt_nrd_front_PAIR.h", "$out\rt_nrd_finish_PAIR.h", "$out\rt_nrd_finish_PARTS.h", "$out\rt_nrd_front_SUN_AMBIENT.h", "$out\rt_nrd_front_LATE_SUN.h", "$out\rt_nrd_front_LATE_SUN_SOLID.h", "$out\rt_nrd_front_LATE_BOUNCE.h", "$out\rt_nrd_finish_SUN_VIEW_Z.h", "$out\rt_nrd_finish_AMBIENT_VIEW_Z.h" -ErrorAction SilentlyContinue
if (Test-Path "$nrd\_Bin\NRD.lib") {
  "NRD: $nrd"
  $nrd_include = @("-imsvc$nrd\Include")
  $nrd_library = @("$nrd\_Bin\NRD.lib", "$nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib")
  # NRD_BOUNCE_MOTION (R-1814): the Light Bounce front makes its REBLUR's motion at the grid from the render motion the
  # add-on wrote before the trace (RT_SCENE_TRACE_MOTION, R-1022); rt_d3d12.hpp binds t16 / u89 for it.
  $nrd_defines = @('-DNRD_BOUNCE_MOTION')
  foreach ($signal in $nrd_signals) {
    $front_defines = if ($signal -eq 'BOUNCE') { @('-D', 'NRD_BOUNCE_MOTION') } else { @() }
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D "NRD_FRONT_$signal" @front_defines -Fh "$out\rt_nrd_front_$signal.h" -Vn "RT_NRD_FRONT_$signal" "$PSScriptRoot\rt_nrd_front.hlsl"
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D "NRD_FINISH_$signal" -Fh "$out\rt_nrd_finish_$signal.h" -Vn "RT_NRD_FINISH_$signal" "$PSScriptRoot\rt_nrd_finish.hlsl"
  }
  # The Light Bounce's SH mode (RT_SCENE_BOUNCE_SH, rt_d3d12.hpp nrd_bounce_sh_): its front, its resolve at the render
  # pixels, and ReSTIR GI's final shading with the light's direction.
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FRONT_BOUNCE -D NRD_BOUNCE_MOTION -D NRD_SH -Fh "$out\rt_nrd_front_BOUNCE_SH.h" -Vn RT_NRD_FRONT_BOUNCE_SH "$PSScriptRoot\rt_nrd_front.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -Fh "$out\rt_nrd_finish_BOUNCE_SH.h" -Vn RT_NRD_FINISH_BOUNCE_SH "$PSScriptRoot\rt_nrd_finish_sh.hlsl"
  # The torches and the paths in one denoiser (R-2412, REBLUR_DIFFUSE_SPECULAR): no host runs it yet.
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FRONT_PAIR -Fh "$out\rt_nrd_front_PAIR.h" -Vn RT_NRD_FRONT_PAIR "$PSScriptRoot\rt_nrd_front.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FINISH_PAIR -Fh "$out\rt_nrd_finish_PAIR.h" -Vn RT_NRD_FINISH_PAIR "$PSScriptRoot\rt_nrd_finish.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FINISH_PAIR -D NRD_FINISH_PARTS -Fh "$out\rt_nrd_finish_PARTS.h" -Vn RT_NRD_FINISH_PARTS "$PSScriptRoot\rt_nrd_finish.hlsl"
  # Its history confidence from rt_di_gradient's blocks (R-2760).
  foreach ($pass in 'LIGHT', 'BLUR', 'CONVERT', 'HOLD') {
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D "CONFIDENCE_$pass" -Fh "$out\rt_di_confidence_$pass.h" -Vn "RT_DI_CONFIDENCE_$pass" "$PSScriptRoot\rt_di_confidence.hlsl"
  }
  if ($env:RENODX_TW_RECORDER_BUILD) {
    # The test arms of its resolve (RENODX_TW_TEST_NRD_SH_ARM).
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D SH_OWN_WINDOW -Fh "$out\rt_nrd_finish_BOUNCE_SH_WINDOW.h" -Vn RT_NRD_FINISH_BOUNCE_SH_WINDOW "$PSScriptRoot\rt_nrd_finish_sh.hlsl"
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D SH_NO_REJITTER -Fh "$out\rt_nrd_finish_BOUNCE_SH_NO_REJITTER.h" -Vn RT_NRD_FINISH_BOUNCE_SH_NO_REJITTER "$PSScriptRoot\rt_nrd_finish_sh.hlsl"
  }
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$rtxdi\Include" -D NRD_SH -Fh "$out\rt_gi_final_nrd.h" -Vn RT_GI_FINAL_NRD "$PSScriptRoot\rt_gi_final.hlsl"
  Dxc -nologo -T cs_6_9 -E main -O3 -I "$rtxdi\Include" -D NRD_SH -D OPACITY_MICROMAPS -Fh "$out\rt_gi_final_nrd_omm.h" -Vn RT_GI_FINAL_NRD_OMM "$PSScriptRoot\rt_gi_final.hlsl"
  # The paths' builds for NRD's Light Bounce (rt_path.hlsli NRD_HIT_CLAMP: each path's hit distance as NVIDIA compresses it;
  # rt_d3d12.hpp nrd_path_twins_, made at the first request that denoises it with NRD), so the builds above, Ray
  # Reconstruction's, carry none of its code.
  foreach ($rays in @(@('', @()), @('_one', @('-D', 'PATH_ONE_SAMPLE')), @('_gi', @('-D', 'PATH_ONE_SAMPLE', '-D', 'GI_RTXDI')))) {
    $own = $rays[1]
    DxcHits -nologo -T cs_6_5 -E main -O3 @regir -D NRD_HIT_CLAMP @own -Fh "$out\rt_path$($rays[0])_nrd.h" -Vn "RT_PATH$($rays[0].ToUpper())_NRD" "$PSScriptRoot\rt_path.cs_6_5.hlsl"
    DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D NRD_HIT_CLAMP @own -D OPACITY_MICROMAPS -Fh "$out\rt_path$($rays[0])_nrd_omm.h" -Vn "RT_PATH$($rays[0].ToUpper())_NRD_OMM" "$PSScriptRoot\rt_path.cs_6_5.hlsl"
    if (Test-Path "$sharc\include\SharcCommon.h") {
      DxcSharc rt_path.cs_6_5 "rt_path_sharc$($rays[0])_nrd" "RT_PATH_SHARC$($rays[0].ToUpper())_NRD" -D SHARC_QUERY=1 -D NRD_HIT_CLAMP @own @regir
    }
  }
  # The late surfaces' paths for a REBLUR of their own (rt_d3d12.hpp nrd_late_bounce_), and its front.
  DxcHits -nologo -T cs_6_5 -E main -O3 @regir -D LATE_SURFACE -D NRD_HIT_CLAMP -Fh "$out\rt_late_path_nrd.h" -Vn RT_LATE_PATH_NRD "$PSScriptRoot\rt_late_path.hlsl"
  DxcHits -nologo -T cs_6_9 -E main -O3 @regir -D LATE_SURFACE -D NRD_HIT_CLAMP -D OPACITY_MICROMAPS -Fh "$out\rt_late_path_nrd_omm.h" -Vn RT_LATE_PATH_NRD_OMM "$PSScriptRoot\rt_late_path.hlsl"
  if (Test-Path "$sharc\include\SharcCommon.h") {
    DxcSharc rt_late_path "rt_late_path_sharc_nrd" "RT_LATE_PATH_SHARC_NRD" -D SHARC_QUERY=1 -D LATE_SURFACE -D NRD_HIT_CLAMP @regir
  }
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FRONT_LATE_BOUNCE -D LATE_SURFACE -Fh "$out\rt_nrd_front_LATE_BOUNCE.h" -Vn RT_NRD_FRONT_LATE_BOUNCE "$PSScriptRoot\rt_nrd_front.hlsl"
  # R-876 (rt_d3d12.hpp): the front for SIGMA and the AO REBLUR at once, and their finishes with the sky from the front's
  # view depth (the plain ones above: RENODX_TW_TEST_NRD_OLD_FRONT / _OLD_FINISH).
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FRONT_SUN -D NRD_FRONT_AMBIENT -Fh "$out\rt_nrd_front_SUN_AMBIENT.h" -Vn RT_NRD_FRONT_SUN_AMBIENT "$PSScriptRoot\rt_nrd_front.hlsl"
  # The late surfaces' SIGMA fronts, one for each layer's own inputs.
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FRONT_SUN -D LATE_SURFACE -Fh "$out\rt_nrd_front_LATE_SUN.h" -Vn RT_NRD_FRONT_LATE_SUN "$PSScriptRoot\rt_nrd_front.hlsl"
  Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D NRD_FRONT_SUN -D LATE_SURFACE -D LATE_SOLID_VIEWS -Fh "$out\rt_nrd_front_LATE_SUN_SOLID.h" -Vn RT_NRD_FRONT_LATE_SUN_SOLID "$PSScriptRoot\rt_nrd_front.hlsl"
  foreach ($signal in 'SUN', 'AMBIENT') {
    Dxc -nologo -T cs_6_5 -E main -O3 -I "$nrd\Shaders" -D "NRD_FINISH_$signal" -D NRD_FINISH_VIEW_Z -Fh "$out\rt_nrd_finish_${signal}_VIEW_Z.h" -Vn "RT_NRD_FINISH_${signal}_VIEW_Z" "$PSScriptRoot\rt_nrd_finish.hlsl"
  }
} else {
  $sdk_missing += "NRD 8f54396 (4.18.1) with the four lines of 94d2fa2, built ($nrd\_Bin\NRD.lib)"
}
# NVIDIA's DLSS SDK (the external\DLSS submodule): its static NGX library and headers.
$ngx_lib = "$root\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib"
if (-not (Test-Path $ngx_lib)) { $sdk_missing += "DLSS SDK, submodule external\DLSS ($ngx_lib)" }
if ($sdk_missing) {
  throw "SDK missing, no helper built (put each in place; a new worktree links the main tree's build\downloads):`n  $($sdk_missing -join "`n  ")"
}
# Paired-neighbour reuse patterns (unified PT U3 item 4, G3): Falcor's 16-bit greyscale PNGs in pairing\ (BSD-3, its
# LICENSE.md there; credits.hpp's notice) into rt_pairing_patterns.h (rt_d3d12.hpp's unified mode uploads it): one uint16
# a texel (WIC's Gray16 decode, the PNG's value), a tile a neighbour, each tile's rows at its own size's stride
# (ReSTIRPathTracing.cpp :1248) but packed right after the last tile, not at Falcor's 256 x 256 slot a tile
# (PairedNeighborTransform.slang :102-105 reads 256 x 256 x index + y x size + x): rt_path.hlsli's read keeps its own
# index. The PNGs are Git LFS files: a clone without git-lfs holds pointer files, said below. BSD-3 clause 2: the licence
# goes beside every helper built with the tiles, FALCOR_PAIRING_LICENSE.md (release_zip.py ships it; rvu3o MUST 1).
Add-Type -AssemblyName PresentationCore
$pairing = [System.Text.StringBuilder]::new()
$null = $pairing.AppendLine('#pragma once').AppendLine('// Generated by build.ps1 from pairing\*.png (NVIDIA Falcor, BSD-3: pairing\LICENSE.md). Do not edit.')
$null = $pairing.AppendLine('#include <array>').AppendLine('#include <cstdint>').AppendLine('namespace twattila::dlaa_helper::pairing {')
$pairing_sets = @(@('DEFAULT', 'neighborCount5-stdev5.3', 5), @('NEAR', 'neighborCount3-stdev2.7', 3))
if ($env:RENODX_TW_RECORDER_BUILD) { $pairing_sets += @(@('PT_PAIR3', 'neighborCount3-stdev16.0', 3), @('PT_PAIR3R', 'neighborCount3-stdev10.6', 3)) }
foreach ($set in $pairing_sets) {
  $sizes = @()
  $values = [System.Collections.Generic.List[string]]::new()
  foreach ($tile in 0..($set[2] - 1)) {
    $png = "$PSScriptRoot\pairing\$($set[1])\neighbor$tile.png"
    $head = [byte[]]::new(24)
    $reader = [System.IO.File]::OpenRead($png)
    try { $null = $reader.Read($head, 0, 24) } finally { $reader.Dispose() }
    if ([System.Text.Encoding]::ASCII.GetString($head).StartsWith('version https://git-lfs')) { throw "$png is a Git LFS pointer: run git lfs pull" }
    $stream = [System.IO.File]::OpenRead($png)
    try {
      $frame = [System.Windows.Media.Imaging.PngBitmapDecoder]::new($stream, 'PreservePixelFormat', 'OnLoad').Frames[0]
      if ($frame.Format -ne [System.Windows.Media.PixelFormats]::Gray16 -or $frame.PixelWidth -ne $frame.PixelHeight) {
        throw "pairing\$($set[1])\neighbor$tile.png: not a square Gray16 PNG ($($frame.Format), $($frame.PixelWidth) x $($frame.PixelHeight))"
      }
      $pixels = [uint16[]]::new($frame.PixelWidth * $frame.PixelHeight)
      $frame.CopyPixels($pixels, $frame.PixelWidth * 2, 0)
    } finally { $stream.Dispose() }
    $sizes += $frame.PixelWidth
    foreach ($value in $pixels) { $values.Add(('0x{0:X4}' -f $value)) }
  }
  $null = $pairing.AppendLine("inline constexpr std::array<uint32_t, $($sizes.Count)> $($set[0])_SIZES = {$($sizes -join ', ')};")
  $null = $pairing.AppendLine("inline constexpr std::array<uint16_t, $($values.Count)> $($set[0])_DELTAS = {")
  for ($row = 0; $row -lt $values.Count; $row += 24) { $null = $pairing.AppendLine('    ' + ($values.GetRange($row, [Math]::Min(24, $values.Count - $row)) -join ', ') + ',') }
  $null = $pairing.AppendLine('};')
}
$null = $pairing.AppendLine('}  // namespace twattila::dlaa_helper::pairing')
[System.IO.File]::WriteAllText("$out\rt_pairing_patterns.h", $pairing.ToString())
Copy-Item "$PSScriptRoot\pairing\LICENSE.md" "$out\FALCOR_PAIRING_LICENSE.md" -Force -ErrorAction Stop
# The blue noise of NRD's rays (R-1819 #5, R-2840): the tables of Heitz et al. 2019 as AMD ships them (MIT: blue_noise\LICENSE.md;
# credits.hpp's notice) into rt_blue_noise.h: 12 slices of 128 x 128 texels of two bytes, a uint32 for four of them (the first in
# the low byte). rt_d3d12.hpp uploads them once (rt_sun.hlsli sun_blue_noise).
# Behind them RTX Remix's 64 masks of one byte for what the game fades (rt_scene.hlsli FadeNumber), two in a slice: 32 slices.
$tables = [System.IO.MemoryStream]::new()
$sha = [System.Security.Cryptography.SHA256]::Create()
try {
  foreach ($table in @(@('sobol_128x128x12.bin', (128 * 128 * 12 * 2), 'd99987d2855bf31a7ba1d7e63c5492e170e34c359c735b4531bb4021daf20012'),
                       @('stbn_128x128x64.bin', (128 * 128 * 64), '1a57faf16d4f290bfe8eec5ccf75298faebdc09da7cbe23ca0dd1b2930a9d748'))) {
    $read = [System.IO.File]::ReadAllBytes("$PSScriptRoot\blue_noise\$($table[0])")
    $hash = [BitConverter]::ToString($sha.ComputeHash($read)).Replace('-', '').ToLowerInvariant()
    if ($read.Length -ne $table[1] -or $hash -ne $table[2]) { throw "blue_noise\$($table[0]): not the tables ($($read.Length) bytes, sha256 $hash)" }
    $tables.Write($read, 0, $read.Length)
  }
} finally { $sha.Dispose() }
$bytes = $tables.ToArray()
$blue = [System.Text.StringBuilder]::new()
$null = $blue.AppendLine('#pragma once').AppendLine('// Generated by build.ps1 from blue_noise\sobol_128x128x12.bin (Heitz et al. 2019, AMD, MIT) and stbn_128x128x64.bin (NVIDIA RTX Remix, MIT): blue_noise\LICENSE.md. Do not edit.')
$null = $blue.AppendLine('#include <array>').AppendLine('#include <cstdint>').AppendLine('namespace twattila::dlaa_helper::blue_noise {')
$words = $bytes.Length / 4
$null = $blue.AppendLine("inline constexpr std::array<uint32_t, $words> TABLE = {")
for ($row = 0; $row -lt $words; $row += 16) {
  $line = for ($word = $row; $word -lt $row + 16; ++$word) { '0x{0:X8}' -f [BitConverter]::ToUInt32($bytes, $word * 4) }
  $null = $blue.AppendLine('    ' + ($line -join ', ') + ',')
}
$null = $blue.AppendLine('};').AppendLine('}  // namespace twattila::dlaa_helper::blue_noise')
[System.IO.File]::WriteAllText("$out\rt_blue_noise.h", $blue.ToString())
Copy-Item "$PSScriptRoot\blue_noise\LICENSE.md" "$out\BLUE_NOISE_LICENSE.md" -Force -ErrorAction Stop
# NVIDIA's Nsight Graphics SDK headers (Apache 2.0, include\nsight_graphics_sdk): main.cpp's frame boundaries for Nsight
# Graphics, nothing without it.
# Reproducible exe (R-1848): one commit builds the same bytes in any folder and on any rebuild. clang's
# -ffile-prefix-map names the tree and the out folder relatively in __FILE__ (clang docs: "Remap file source paths in
# debug info, predefined preprocessor macros and __builtin_FILE()"); /Brepro writes no time into the objects (clang-cl)
# and a hash of the output as the PE timestamp (lld-link, clang-cl's linker here). The sources go to clang-cl relative
# to the tree (from the tree's folder, objects and exe into $out): clang-cl names each anonymous namespace by a hash of
# the main file's path as given, which -ffile-prefix-map does not change.
$cxx = @('/nologo', '-std:c++20', '/O2', '/MT', '/EHsc', '/DWIN32', '/D_WINDOWS', '-DNOMINMAX',
  '/Brepro', "/clang:-ffile-prefix-map=$root=.", "/clang:-ffile-prefix-map=$out=out",
  '-D_ITERATOR_DEBUG_LEVEL=0', "-imsvc$root\include", "-imsvc$root\external\reshade", "-imsvc$root\external\DLSS\include",
  "-imsvc$root\external\Streamline\include") + $nvapi_include + $omm_include + $aftermath_include + $fsr_include + $xess_include + $nrd_include + $nrd_defines + $neeat_include + $recorder_include + $control_defines
Push-Location $root
try {
  # RTX Remix's and RTXDI's C++ first: a lab build's caching compilers (build_cache) write the shaders' headers at the first clang-cl call.
  $others_cpp = @("$("$PSScriptRoot".Substring("$root".Length + 1))\remix\rtx_texture_streaming.cpp") + $regir_cpp
  & "C:\Program Files\LLVM\bin\clang-cl.exe" @cxx /c @others_cpp "/Fo$out/"
  if ($LASTEXITCODE -ne 0) { throw "RTX Remix's or RTXDI's C++ failed to build (clang-cl exit $LASTEXITCODE)" }
  # The shaders' bytes compile in an object of their own (R-2592), kernels.cpp, made here from the headers above: main.cpp
  # finds in kernels\, before $out, headers of the same names that only declare them, so a C++ change reads none of the
  # bytes' 180 MB of text. Each is a span without its size, so a changed shader leaves main.cpp's text, and its cached
  # object, as it was; one whose sizeof the C++ asks for is an array with its size (write std::data and std::size instead).
  # A new shader needs only its Dxc line and its #include. /Gw: the linker drops an array that nothing reads.
  New-Item -ItemType Directory -Force "$out\kernels" | Out-Null
  Remove-Item "$out\kernels\*"  # rt_d3d12.hpp asks __has_include
  Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Threading.Tasks;
public static class ShaderHeaders {
  static int Digit(byte c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }
  // Each header's array (dxc -Fh: 0x and two digits a byte, the file's last braces) into kernels\<header>.bin; their sizes.
  public static int[] Extract(string folder, string[] headers) {
    var sizes = new int[headers.Length];
    Parallel.For(0, headers.Length, new ParallelOptions { MaxDegreeOfParallelism = 4 }, i => {
      byte[] text = File.ReadAllBytes(folder + "\\" + headers[i]);
      int at = Array.LastIndexOf(text, (byte)'{');
      var bytes = new byte[(text.Length - at) / 5];
      for (; text[at] != '}'; ++at) {
        if (text[at] == 'x') bytes[sizes[i]++] = (byte)(Digit(text[at + 1]) * 16 + Digit(text[at + 2]));
      }
      // A shader container names its own size in bytes at 24.
      if (BitConverter.ToInt32(bytes, 24) != sizes[i]) throw new InvalidDataException(headers[i] + " holds no whole shader container");
      Array.Resize(ref bytes, sizes[i]);
      File.WriteAllBytes(folder + "\\kernels\\" + headers[i] + ".bin", bytes);
    });
    return sizes;
  }
}
'@
  $headers = @($kernels.Keys)
  $sizes = [ShaderHeaders]::Extract($out, $headers)
  $sized = @{}
  Select-String -Path "$PSScriptRoot\*.hpp", "$PSScriptRoot\*.cpp" -Pattern 'sizeof\((\w+)\)' -AllMatches | ForEach-Object { $_.Matches } | ForEach-Object { $sized[$_.Groups[1].Value] = $true }
  $source = for ($i = 0; $i -lt $headers.Count; ++$i) {
    $name = $kernels[$headers[$i]]
    $bytes = "[] = {`n#embed `"kernels/$($headers[$i]).bin`"`n};`n"
    if ($sized[$name]) {
      [IO.File]::WriteAllText("$out\kernels\$($headers[$i])", "extern const unsigned char $name[$($sizes[$i])];`n")
      "#include `"kernels/$($headers[$i])`"`nconst unsigned char $name$bytes"
    } else {
      [IO.File]::WriteAllText("$out\kernels\$($headers[$i])", "#include <span>`nextern const std::span<const unsigned char> $name;`n")
      "#include `"kernels/$($headers[$i])`"`nstatic const unsigned char ${name}_BYTES${bytes}constinit const std::span<const unsigned char> $name(${name}_BYTES);`n"
    }
  }
  [IO.File]::WriteAllText("$out\kernels.cpp", -join $source)
  # The twins' pairs for rt_d3d12.hpp (neeat_twins_, material_twins_, pt_material_set_), by the build without (beside the headers it includes:
  # the ones that only declare).
  function WriteTwins($file, $what, $ending, $lists) {
    $all = @($lists.Values | ForEach-Object { $_ })
    [IO.File]::WriteAllText("$out\kernels\$file", "// Made by build.ps1: each build that lights a hit, and its twin whose hits $what.`n#include <span>`n#include <utility>`n" +
      -join ($all | ForEach-Object { "#include `"$($_ -replace "$ending\.h$", '.h')`"`n#include `"$_`"`n" }) + "namespace twattila::dlaa_helper {`n" +
      -join ($lists.Keys | ForEach-Object {
        "inline const std::pair<std::span<const unsigned char>, std::span<const unsigned char>> $_[] = {`n" +
        -join ($lists[$_] | ForEach-Object { $name = $kernels[$_]; "    {$($name -replace "$ending$", ''), $name},`n" }) + "};`n"
      }) + "}  // namespace twattila::dlaa_helper`n")
  }
  WriteTwins 'rt_neeat_twins.h' 'pick the torches by NEE-AT' '_neeat' ([ordered]@{ NEEAT_TWINS = @($kernels.Keys | Where-Object { $_ -match '_neeat\.h$' }) })
  WriteTwins 'rt_material_twins.h' "read the game's own materials" '_materials' ([ordered]@{ MATERIAL_TWINS = @($material_twins -notlike 'rt_pt_*')
                                                                                              PT_MATERIAL_TWINS = @($material_twins -like 'rt_pt_*') })
  WriteTwins 'rt_sorted_twins.h' 'are sorted (Shader Execution Reordering)' '_ser' ([ordered]@{ SORTED_TWINS = @($sorted_twins) })
  # Their names in the same order, for the log.
  [IO.File]::AppendAllText("$out\kernels\rt_sorted_twins.h", "namespace twattila::dlaa_helper {`ninline constexpr const char* SORTED_TWIN_NAMES[] = {`n" +
    -join ($sorted_twins | ForEach-Object { "    `"$($_ -replace '\.h$', '')`",`n" }) + "};`n}  // namespace twattila::dlaa_helper`n")
  & "C:\Program Files\LLVM\bin\clang-cl.exe" /nologo -std:c++20 /c /O2 /MT /EHsc /Gw /Brepro -D_ITERATOR_DEBUG_LEVEL=0 -Wno-c23-extensions "/clang:-ffile-prefix-map=$out=out" "$out\kernels.cpp" "/Fo$out/"
  if ($LASTEXITCODE -ne 0) { throw "kernels.cpp failed to build (clang-cl exit $LASTEXITCODE)" }
  & "C:\Program Files\LLVM\bin\clang-cl.exe" @cxx /c @($regir_cpp -notlike '*.cpp') "/I$out\kernels" "/I$out" "$("$PSScriptRoot".Substring("$root".Length + 1))\main.cpp" "/Fo$out/"
  if ($LASTEXITCODE -ne 0) { throw "main.cpp failed to build (clang-cl exit $LASTEXITCODE)" }
  & "C:\Program Files\LLVM\bin\clang-cl.exe" /nologo "$out\main.obj" @($others_cpp -like '*.cpp' | ForEach-Object { "$out\$([IO.Path]::GetFileNameWithoutExtension($_)).obj" }) "$out\kernels.obj" `
    "/Fe$out\renodx-tw-dlaa64.exe" /link /SUBSYSTEM:WINDOWS /Brepro `
    $ngx_lib @nvapi_library @nrd_library d3d11.lib d3d12.lib dxgi.lib shell32.lib version.lib user32.lib advapi32.lib wintrust.lib crypt32.lib dbghelp.lib `
    delayimp.lib /DELAYLOAD:dxgi.dll /DELAYLOAD:d3d11.dll /DELAYLOAD:d3d12.dll /DELAYLOAD:dbghelp.dll `
    /DEPENDENTLOADFLAG:0x800  # LOAD_LIBRARY_SEARCH_SYSTEM32: what the exe imports itself comes from Windows' folder only
  if ($LASTEXITCODE -ne 0) { throw "renodx-tw-dlaa64.exe failed to build (clang-cl exit $LASTEXITCODE)" }
} finally { Pop-Location }
