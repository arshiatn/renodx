# NRD's AO rays and the half-size pass's (tests.cpp): dlaa_helper/rt_trace.cs_6_5.hlsl's NRD_AO_HIT_DISTANCE build and rt_ao_half.hlsl as they are must pass; then each of
# $mutants, a changed copy of a shader file, must fail in the patch it names. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# The runs hold a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock ticket, not
# no lock). -NoLock: the caller already holds the GPU lock. Never on WARP.
# -Out: the test program's folder (default: testbin\tw_nrd_ao\<worktree>).
# -NoMutants: the shaders as they are only. -CompileOnly / -NoCompile: the program and its shaders, the mutants' too (inside build_lock: tw_translate_ahead.hpp), then the run.
# -Only: the mutants of the runs whose name begins so.
param([string]$Bin = '', [string]$Lock = '', [switch]$NoLock, [switch]$NoMutants, [switch]$CompileOnly, [switch]$NoCompile, [string]$Out = '', [string]$Only = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($Out -ne '') { $Out } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_ao') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:nrd_ao.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'NRD AO test compile failed' }
}

# The patch that must fail (<run>/<patch>), the file, what it says, what the mutant says.
$mutants = @(
  @('half/blade_up_normal', 'rt_ao_half.hlsl', 'if (card) start = position.xyz', 'if (false) start = position.xyz'),  # every ray from the near side
  @('half/sail_from_behind', 'rt_ao_half.hlsl', 'NrdNormal(guide, depth_normal, sun[uint2(1, 0)].xyz - position.xyz)', '((dot(guide, guide) > 0.5f) ? normalize(guide) : depth_normal)'),  # not turned: its front's
  @('half_no_grass/blade_up_normal', 'rt_ao_half.hlsl', 'if (card) start = position.xyz', "if (!card) continue;`n      start = position.xyz"),  # blocked without a ray
  @('every/blade_up_normal', 'rt_trace.cs_6_5.hlsl', 'if (card) ray_start = position.xyz', 'if (false) ray_start = position.xyz'),  # every ray from the near side
  @('every/sail_from_behind', 'rt_trace.cs_6_5.hlsl', 'rays_normal = NrdNormal(guide_normals[id.xy].xyz, depth_normal, sun[uint2(1, 0)].xyz - position.xyz);', 'rays_normal = normalize(guide_normals[id.xy].xyz);'),  # not turned: its front's
  @('every/solid_at_60', 'rt_trace.cs_6_5.hlsl', 'rays_normal = NrdNormal(guide_normals[id.xy].xyz, depth_normal, sun[uint2(1, 0)].xyz - position.xyz);', 'rays_normal = depth_normal + (1e-30f * guide_normals[id.xy].xyz);'),  # the depth's normal, as before; the guide stays bound
  @('half_drawn/solid_at_45', 'rt_ao_half.hlsl', 'if (UnderFace(face, direction)) continue;', ''),  # a solid's ray under its triangle from the other side: 1
  @('half_drawn/blade_up_normal', 'rt_scene.hlsli', 'return !face.plant && UnderTriangle(face, direction);', 'return UnderTriangle(face, direction);'),  # the plant's bit not asked
  @('drawn/blade_up_normal', 'rt_trace.cs_6_5.hlsl', 'blade = face.plant;', 'blade = false;'),
  @('drawn/solid_before_grass', 'rt_camera.hlsli', 'face = DrawnFaceOf(geo_normals[pixel], uint2(pixel), 0u);', 'face = DrawnFaceOf(0u);'),  # the drawn normals not read: 0.45 m off
  @('nvidia/hit_at_100_metres', 'rt_trace.cs_6_5.hlsl', '.w) * REBLUR_HIT_DISTANCE_PARAMETERS.y', '.w) * 0.f'),  # B left out
  @('reach_row/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '.w) * REBLUR_HIT_DISTANCE_PARAMETERS.y', '.w) * 0.f'),  # one distance on every surface
  @('campaign/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', 'const float ray_range = ambient_range', 'const float ray_range = REBLUR_HIT_DISTANCE_PARAMETERS.x'),  # 3 world units
  @('own_range/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '(path_flags & PATH_AO_NRD_PARAMETERS) != 0u) ?', 'true) ?'),  # the test arm's range with B
  @('nvidia/solid_at_90', 'rt_trace.cs_6_5.hlsl', '} else if (below && !blade) {', '} else if (false) {'),  # the drop left out
  @('nvidia/blade_up_normal', 'rt_trace.cs_6_5.hlsl', '} else if (below && !blade) {', '} else if (below) {'),  # blades as solids
  @('nvidia/blade_before_wall', 'rt_trace.cs_6_5.hlsl', 'ray_start = (leaf ? through_leaf : below) ? position.xyz', 'ray_start = false ? position.xyz'),  # from the near side: into the card itself
  @('nvidia/leaf_from_behind', 'rt_trace.cs_6_5.hlsl', 'leaf = ShowsCard(position, LEAVES);', 'leaf = false;'),  # leaves as solids
  @('nvidia/leaf_at_90', 'rt_trace.cs_6_5.hlsl', 'LEAF_THROUGH_SHARE = 0.25f', 'LEAF_THROUGH_SHARE = 1.f'),  # every draw of a leaf through it
  @('nvidia/leaf_from_behind', 'rt_trace.cs_6_5.hlsl', '          direction = -direction;', '          direction = direction;'),  # through, but not turned round
  @('nvidia/solid_before_grass', 'rt_trace.cs_6_5.hlsl', 'grass_ray, scene_ray_flags, GRASS_STILL)', 'grass_ray, scene_ray_flags, 0u)'),  # grass no occluder
  @('nvidia/solid_guide_at_130', 'rt_nrd_normal.hlsli', 'GUIDE_BEHIND = -0.5f', 'GUIDE_BEHIND = -0.99f'),  # turned from 172 degrees only
  @('nvidia/solid_with_grass_behind', 'rt_camera.hlsli', 'const float reach = 2.f * SurfaceOffset', 'const float reach = 200.f * SurfaceOffset'),  # a card looked for too wide
  @('nvidia/solid_at_an_outline', 'rt_nrd_normal.hlsli', ' && dot(normal, to_camera) < 0.f', ''),  # turned by the depth's normal alone
  @('sun/solid_in_grass', 'rt_sun_pixel.hlsli', '(((flags & NRD_SUN) != 0u) ? RAY_FLAG_NONE : RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH)', 'RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH'),  # the first blade's distance
  # A limit put back into the one loop, with the old answers: past 256 holes the light comes through, past 64 too, past 64 it is dark.
  @('sun/hit_at_10_metres', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  uint query##_met = 0u; while (query.Proceed()) { if (++query##_met > 256u) { query.Abort(); break; } \'),
  @('open_share/hit_at_10_metres', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  uint query##_met = 0u; while (query.Proceed()) { if (++query##_met > 256u) { query.Abort(); break; } \'),
  @('sun/solid_at_60', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  uint query##_met = 0u; while (query.Proceed()) { if (++query##_met > 64u) { query.Abort(); break; } \'),
  @('nvidia/solid_at_60', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  uint query##_met = 0u; while (query.Proceed()) { if (++query##_met > 64u) { query.CommitNonOpaqueTriangleHit(); break; } \'),
  @('half/solid_at_60', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  uint query##_met = 0u; while (query.Proceed()) { if (++query##_met > 64u) { query.CommitNonOpaqueTriangleHit(); break; } \'),
  @('sun_cards/solid_at_90', 'rt_scene.hlsli', '    } else if (!OfStartCard(record_index, query.CandidatePrimitiveIndex())', '    } else if (!OfStartCard(record_index, query.CandidatePrimitiveIndex())) { query.CommitNonOpaqueTriangleHit(); if (!nearest) query.Abort(); } else if (!OfStartCard(record_index, query.CandidatePrimitiveIndex())'),  # a clear card blocks
  @('open_share/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', ' && (path_flags & PATH_AO_OPEN_SHARE) == 0u', ''),  # hit distances where the open share is asked
  @('nvidia/sail_from_behind', 'rt_nrd_normal.hlsli', '? -normal : normal', '? normal : normal'),  # the turn left out
  @('nvidia/blade_leaning_over_ground', 'rt_nrd_normal.hlsli', 'GUIDE_BEHIND = -0.5f', 'GUIDE_BEHIND = 0.f'),  # an up normal turned into the ground
  @('no_guides/sail_from_behind', 'rt_trace.cs_6_5.hlsl', '(nrd_hit_distance && (path_flags & PATH_GUIDES) != 0u) ? guide_normals[id.xy].xyz : 0.f', '-guide_normals[id.xy].xyz.zxy'),  # guides read where none are
  @('open_share_guides/solid_at_90', 'rt_trace.cs_6_5.hlsl', '(nrd_hit_distance && (path_flags & PATH_GUIDES) != 0u)', '((path_flags & PATH_GUIDES) != 0u)'),  # Faster AO's rays around the guide, without the test below (R-3047)
  @('nvidia/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '? reached : (float)escaped', '? (float)escaped : (float)escaped'),  # the open share's
  @('nvidia/sail_from_behind', 'rt_trace.cs_6_5.hlsl', '!= 0u) ambient_signal[id.xy] = nrd_signal;', '!= 0u) ambient_signal[id.xy] = 2.f - nrd_signal;'),
  @('nvidia/sail_from_behind', 'rt_trace.cs_6_5.hlsl', '    if ((path_flags & PATH_AO_SIGNAL) != 0u) ambient_signal[id.xy] = nrd_signal;', ''),  # not written
  @('nvidia/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '!= 0u) ambient_signal[id.xy] = nrd_signal;', '!= 0u) ambient_signal[id.xy] = round(nrd_signal * 127.5f) / 127.5f;'),  # 8 bits
  @('quarter/sail_from_behind', 'rt_trace.cs_6_5.hlsl', '    if ((path_flags & PATH_AO_SIGNAL) != 0u) ambient_signal[pixel] = nrd_signal;', ''),
  @('quarter/sail_from_behind', 'rt_trace.cs_6_5.hlsl', 'ambient_signal[pixel] = nrd_signal;', 'ambient_signal[id.xy] = nrd_signal;'),  # its own pixel alone
  @('nvidia/hit_at_10_metres', 'rt_nrd_blue_noise.hlsli', 'const uint3 texel = uint3((cell + 1u) & 127u, 4u + (frame & 7u));', 'const uint3 texel = uint3((cell + 1u) & 127u, 4u + (frame & 3u));'),  # SIGMA's cycle
  @('nvidia/hit_at_10_metres', 'rt_nrd_blue_noise.hlsli', 'const uint3 texel = uint3((cell + 1u) & 127u, 4u + (frame & 7u));', 'const uint3 texel = uint3((cell + 1u) & 127u, frame & 7u);'),  # from the sun's slices on
  @('nvidia/hit_at_10_metres', 'rt_nrd_blue_noise.hlsli', 'const uint3 texel = uint3((cell + 1u) & 127u, 4u + (frame & 7u));', 'const uint3 texel = uint3(cell & 127u, 4u + (frame & 7u));'),  # not moved by the bounce
  @('nvidia/hit_at_10_metres', 'rt_nrd_blue_noise.hlsli', ', path)', ', 0u)'),  # every path the same numbers
  @('nvidia/hit_at_10_metres', 'rt_nrd_blue_noise.hlsli', 'NrdWeyl2D(rsqrt(float2(11.f, 13.f)), 1u)', '0.f'),
  @('nvidia/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '2u * ray + 1u, float2', '2u * ray, float2'),  # the specular paths'
  @('nvidia/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', 'pair = float2(1.f - blue.y, blue.x);', 'pair = blue;'),  # the two numbers' roles
  @('nvidia/solid_at_60', 'rt_trace.cs_6_5.hlsl', 'pair = float2(1.f - blue.y, blue.x);', 'pair = float2(1.f - blue.y, 1.f - blue.x);'),  # the azimuth
  @('nvidia/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '      if (blue_noise) {', '      if (false) {'),  # the gradient noise
  @('quarter/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', 'NrdOcclusionNoise(quarter ? (id.xy >> 1u) : id.xy', 'NrdOcclusionNoise(id.xy'),  # the render pixel's
  @('no_mask/hit_at_10_metres', 'rt_nrd_blue_noise.hlsli', '  if (mask_width == 0u) return otherwise;', ''),
  @('no_signal/sail_from_behind', 'rt_trace.cs_6_5.hlsl', '    if ((path_flags & PATH_AO_SIGNAL) != 0u) ambient_signal[id.xy] = nrd_signal;', '    ambient_signal[id.xy] = nrd_signal;'),
  @('campaign/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '        ao_ray.TMax = NRD_RAY_REACH;', ''),  # rays ended at the range
  @('nvidia/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '        reached += 0.5f * ReblurCompressed(met ? ao_ray.TMax : 1e30f, ray_range);', '        reached += ao_ray.TMax / ray_range;'),  # the old library's
  @('amd/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', '        reached += ao_ray.TMax / ray_range;', '        reached += 0.5f * ReblurCompressed(ao_ray.TMax, ray_range);'),  # AMD's own changed with NRD's
  @('amd/hit_at_10_metres', 'rt_trace.cs_6_5.hlsl', 'nrd_signal = reached_nrd / ambient_rays;', 'nrd_signal = 2.f * ambient_visibility;'),
  # Grass in Ray Tracing (R-2509).
  @('every_ray/solid_before_grass', 'rt_scene.hlsli', 'return (instances != 0u) ? instances : SOLID_THINGS;', 'return SOLID_THINGS;'),  # the lower step called Every Ray
  @('torch/fog', 'rt_scene.hlsli', 'return (instances != 0u) ? instances : SOLID_THINGS;', 'return (instances == 1u) ? instances : SOLID_THINGS;'),  # as above, b0's word still read: this run writes it
  @('every_ray/solid_before_grass', 'rt_scene.hlsli', 'return (instances != 0u) ? instances : SOLID_THINGS;', 'return (instances != 0u) ? (instances | 0x20u) : SOLID_THINGS;'),  # the still copies too
  @('torch/list', 'rt_lights.hlsli', 'VisibilityReach(reach, SHADE_RAY_OFFSET), SceneRays());', 'VisibilityReach(reach, SHADE_RAY_OFFSET), ((SceneRays() == 1u) ? SceneRays() : SOLID_THINGS));'),  # one kind of ray left at the lower step
  @('every_ray/solid_before_grass', 'rt_trace.cs_6_5.hlsl', 'if (AMBIENT_GRASS && !GrassInEveryRay()) {', 'if (AMBIENT_GRASS) {'),  # the short ray to the still copies beside it
  @('half_every_ray/blade_up_normal', 'rt_ao_half.hlsl', ' && !GrassInEveryRay()', ''),
  @('sun_every_ray/solid_with_grass_behind', 'rt_sun_pixel.hlsli', 'SUN_RAYS_GRASS_APART, start_t_min)', 'SceneRays(), start_t_min)'),  # the sun's ray given the row
  @('torch/list_deep', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  for (uint query##_asked = 0u; query##_asked < 256u && query.Proceed(); ++query##_asked) { \'),  # a cap of 256 candidates again
  @('torch/fog_deep', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  for (uint query##_asked = 0u; query##_asked < 256u && query.Proceed(); ++query##_asked) { \'),  # a cap of 256 candidates again
  @('torch/ambient_distance_deep', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  for (uint query##_asked = 0u; query##_asked < 256u && query.Proceed(); ++query##_asked) { \'),  # a cap of 256 candidates again
  @('torch/ambient_share_deep', 'rt_scene.hlsli', '  while (query.Proceed()) {                                               \', '  for (uint query##_asked = 0u; query##_asked < 256u && query.Proceed(); ++query##_asked) { \'),  # a cap of 256 candidates again
  @('blades/2 cm at 5 m', 'rt_scene.hlsli', '((dot(direction, face) >= 0.f) ? face : -face)', '((dot(direction, face) >= 0.f) ? -face : face)')  # from the wrong side of the drawn triangle
)

$mutants = @($mutants | Where-Object { $_[0].StartsWith($Only) })

# Each mutant's run of the test; $Each sees $mutant, $patch, $said and $code. In the shaders' tree its files are changed and put back.
function Invoke-Mutants([scriptblock]$Each) {
  $source = Join-Path $repairRoot 'src\games\twattila'
  $tree = Join-Path $testBuild 'mutant'
  $copy = Join-Path $tree 'src\games\twattila'
  foreach ($file in Get-ChildItem -LiteralPath $source -Recurse -File -Include '*.hlsl', '*.hlsli', '*.h') {
    $target = Join-Path $copy $file.FullName.Substring($source.Length + 1)
    New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
    Copy-Item -LiteralPath $file.FullName -Destination $target -Force
  }
  New-Item -ItemType Directory -Force -Path (Join-Path $tree 'test\tw_nrd_ao') | Out-Null
  Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'grass_probe.hlsl') -Destination (Join-Path $tree 'test\tw_nrd_ao') -Force
  foreach ($mutant in $mutants) {
    $patch = $mutant[0]
    for ($at = 1; $at -lt $mutant.Count; $at += 3) {
      $text = [IO.File]::ReadAllText((Join-Path $source "dlaa_helper\$($mutant[$at])"))
      if ($text.Split([string[]]@($mutant[$at + 1]), [StringSplitOptions]::None).Count -ne 2) { throw "$patch`: $($mutant[$at]) must say once: $($mutant[$at + 1])" }
      [IO.File]::WriteAllText((Join-Path $copy "dlaa_helper\$($mutant[$at])"), $text.Replace($mutant[$at + 1], $mutant[$at + 2]))
    }
    $said = @(& (Join-Path $testBuild 'nrd_ao.exe') $tree $Bin $patch.Split('/')[0])
    $code = $LASTEXITCODE
    . $Each
    for ($at = 1; $at -lt $mutant.Count; $at += 3) {
      Copy-Item -LiteralPath (Join-Path $source "dlaa_helper\$($mutant[$at])") -Destination (Join-Path $copy "dlaa_helper\$($mutant[$at])") -Force
    }
  }
}
$env:RTXDI_INCLUDE = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd\Include'  # grass_probe.hlsl's DI kernels
if (-not (Test-Path -LiteralPath $env:RTXDI_INCLUDE)) { throw "No $env:RTXDI_INCLUDE`: configure the build first (it fetches RTXDI)" }
if ($CompileOnly) {
  $env:RENODX_TW_TRANSLATE_AHEAD = '1'
  $all = Join-Path $testBuild 'ahead_every_run.txt'
  Set-Content -LiteralPath $all -Value $null
  # What a walk said of itself, with the line it stopped at; the whole of it in $all.
  $tell = {
    param($lines)
    Add-Content -LiteralPath $all -Value $lines
    @($lines | Where-Object { $_ -like 'setup: *' -or $_ -like 'ahead: *' }) -join '; '
  }
  # Behind each walk, before the next mutant: the driver makes its programs (tw_pipelines_ahead.hpp; nothing is sent to the card).
  $make = {
    param($tree, $only)
    $env:RENODX_TW_TRANSLATE_AHEAD = $null
    $env:RENODX_TW_PIPELINES_AHEAD = '1'
    & $tell @(& (Join-Path $testBuild 'nrd_ao.exe') $tree $Bin @($only))
    $env:RENODX_TW_PIPELINES_AHEAD = $null
    $env:RENODX_TW_TRANSLATE_AHEAD = '1'
  }
  try {
    & $tell @(& (Join-Path $testBuild 'nrd_ao.exe') $repairRoot $Bin)
    & $make $repairRoot @()
    if (-not $NoMutants) { Invoke-Mutants { "$patch`: $(& $tell $said); $(& $make $tree $patch.Split('/')[0])" } }
  } finally {
    $env:RENODX_TW_TRANSLATE_AHEAD = $null
    $env:RENODX_TW_PIPELINES_AHEAD = $null
    $global:LASTEXITCODE = 0
  }
  return
}

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_ao (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 1 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'nrd_ao.exe') $repairRoot $Bin
  if ($LASTEXITCODE -ne 0) { throw 'NRD AO test failed' }
  if (-not $NoMutants) {
    $missed = 0
    Invoke-Mutants {
      $caught = $code -eq 1 -and @($said | Where-Object { $_.StartsWith("FAIL ${patch}:") }).Count -eq 1
      if (-not $caught) {
        ++$script:missed  # the block runs in Invoke-Mutants' scope: without "script:" the count stays there and a mutant that passed is green
        "MUTANT NOT CAUGHT by $patch`: $($mutant[2]) -> $($mutant[3])"
        $said
      }
    }
    "$($mutants.Count) mutants, $missed not caught by their patch"
    if ($missed -ne 0) { throw 'NRD AO: a mutant passed' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
# The last mutant ended the exe with 1.
$global:LASTEXITCODE = 0
