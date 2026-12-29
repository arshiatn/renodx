# The sun through cloth under NRD's SIGMA (tests.cpp, R-2916): the helper's trace, front and finish on the graphics card at 4K, with
# NRD (build\downloads\nrd\NRD_94d2fa2_mix, as build.ps1's). Its planted fault, NRD-Sample's own form, is an arm of the one run. amd64.
# Then -Part skin: the sun's rays on skin turned from the sun, -Part built_in: SIGMA without history, the sun at Built-in, and -Part seen: the
# pixels that show an awning (rt_seen_cloth.hlsl); their planted
# faults are arms of those runs (all parts by default).
# The run holds a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the run. -Pictures: a folder for the pictures.
# -Out: the folder of the programs, one a worktree by default.
param([string]$Bin = '', [string]$Nrd = '', [string]$Lock = '', [string]$Pictures = '', [string]$Out = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile,
      [ValidateSet('all', 'cloth', 'skin', 'built_in', 'seen')][string]$Part = 'all')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $root 'src\games\twattila\dlaa_helper'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_94d2fa2_mix' }
$testBuild = if ($Out -ne '') { $Out } else { Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_cloth_sigma\$(Split-Path -Leaf $root)" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  # The shaders with a fault each for the part skin: changed copies in a folder each, their other files the helper's own.
  $planted = Join-Path $testBuild 'planted'
  $face = 'HitSurfacePoint(own_record, own_query.CommittedPrimitiveIndex(), own_query.CommittedTriangleBarycentrics(), own_query.CommittedObjectToWorld3x4(), own.Direction).face_normal'
  $away = "dot($face, toward_sun.xyz) <= -sun_cone"
  foreach ($fault in @(@('skin', 'rt_sun_pixel.hlsli', '!GuideHas(guide.a, GUIDE_LIT_BEHIND)', 'guide.a < 3.f'),
                       @('mark', 'rt_sun_pixel.hlsli', '!GuideHas(guide.a, GUIDE_LIT_BEHIND)', 'guide.a < GUIDE_LIT_BEHIND'),
                       @('skin', 'rt_nrd_front.hlsl', '(normal, roughness, NrdMaterialId(guide_texel.a))', '(normal, roughness, guide_texel.a)'),
                       @('no_face', 'rt_sun_pixel.hlsli', $away, 'true'),
                       @('always_lit', 'rt_sun_pixel.hlsli', $away, 'false'),
                       @('depth_normal', 'rt_sun_pixel.hlsli', $face, 'normal'),
                       @('no_disk', 'rt_sun_pixel.hlsli', '<= -sun_cone', '<= 0.f'),
                       @('glint_8', 'rt_sun_pixel.hlsli', 'GuideHas(guide.a, GUIDE_GLINT)', 'GuideHas(guide.a, 8.f)'),
                       @('sheet', 'rt_sun_pixel.hlsli', 'ShowsSheet(id.xy, guide_normals[id.xy].a)', 'GuideHas(guide_normals[id.xy].a, GUIDE_GLINT)'),
                       @('awning', 'rt_sun_pixel.hlsli', 'ShowsSheet(id.xy, guide_normals[id.xy].a)', 'GuideHas(guide_normals[id.xy].a, GUIDE_SHEET)'),
                       @('holes', 'rt_sun_pixel.hlsli', '((shown_flags & RECORD_THIN) == 0u && ((shown_flags & RECORD_MASKED) == 0u || (shown_flags & RECORD_GRASS) != 0u))',
                         '((shown_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (shown_flags & RECORD_GRASS) != 0u)'),
                       @('seen_cull', 'rt_seen_cloth.hlsl', ' | RAY_FLAG_CULL_OPAQUE)', ')'),
                       @('seen_whole', 'rt_seen_cloth.hlsl', '&& ClothAt(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics())', ''),
                       @('seen_any', 'rt_seen_cloth.hlsl', 'RAY_FLAG_NONE, TABLE_CLOTH, shown', 'RAY_FLAG_NONE, SOLIDS, shown'),
                       @('seen_skin', 'rt_seen_cloth.hlsl', 'if ((texel.w & 3u) == 1u) light_surface', 'light_surface'),
                       @('seen_turned', 'rt_scene.hlsli', 'return view.SampleLevel(alpha_sampler, uv, 0.f).r >= 0.5f;', 'return view.SampleLevel(alpha_sampler, uv.yx, 0.f).r >= 0.5f;'),
                       @('sheet', 'rt_nrd_finish.hlsl', ': 0.f, tint[id.xy].a);', ': 0.f, 1.f);'))) {
    $text = [IO.File]::ReadAllText("$helper\$($fault[1])")
    if ($text.Split([string[]]@($fault[2]), [StringSplitOptions]::None).Count -ne 2) { throw "$($fault[1]) must say once: $($fault[2])" }
    New-Item -ItemType Directory -Force -Path "$planted\$($fault[0])" | Out-Null
    [IO.File]::WriteAllText("$planted\$($fault[0])\$($fault[1])", $text.Replace($fault[2], $fault[3]))
    foreach ($kernel in 'rt_trace.cs_6_5.hlsl', 'rt_seen_cloth.hlsl') {
      if ($kernel -ne $fault[1]) { Copy-Item -LiteralPath "$helper\$kernel" -Destination "$planted\$($fault[0])" -Force }
    }
  }
  $shaders = @(
    @('truth', "$PSScriptRoot\truth.hlsl", @()),
    @('trace', "$helper\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE')),
    @('trace_lit', "$helper\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-D', 'CONTROL_CLOTH_LIT')),
    @('trace_white', "$helper\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-D', 'CONTROL_SIGMA_WHITE')),
    @('trace_cloth_twice', "$helper\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-D', 'CONTROL_SIGMA_WHITE', '-D', 'CONTROL_CLOTH_TWICE')),
    @('trace_skin_fault', "$planted\skin\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_no_face', "$planted\no_face\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_always_lit', "$planted\always_lit\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_depth_normal', "$planted\depth_normal\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_no_disk', "$planted\no_disk\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_glint_8', "$planted\glint_8\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_mark_fault', "$planted\mark\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_sheet_fault', "$planted\sheet\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_awning_fault', "$planted\awning\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_holes_fault', "$planted\holes\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('seen', "$helper\rt_seen_cloth.hlsl", @()),
    @('seen_cull', "$planted\seen_cull\rt_seen_cloth.hlsl", @('-I', $helper)),
    @('seen_whole', "$planted\seen_whole\rt_seen_cloth.hlsl", @('-I', $helper)),
    @('seen_any', "$planted\seen_any\rt_seen_cloth.hlsl", @('-I', $helper)),
    @('seen_skin', "$planted\seen_skin\rt_seen_cloth.hlsl", @('-I', $helper)),
    @('seen_turned', "$planted\seen_turned\rt_seen_cloth.hlsl", @('-I', $helper)),
    @('finish_sheet_fault', "$planted\sheet\rt_nrd_finish.hlsl", @('-D', 'NRD_FINISH_SUN', '-D', 'NRD_FINISH_VIEW_Z', '-I', $helper)),
    @('front', "$helper\rt_nrd_front.hlsl", @('-D', 'NRD_FRONT_SUN')),
    @('front_skin_fault', "$planted\skin\rt_nrd_front.hlsl", @('-D', 'NRD_FRONT_SUN', '-I', $helper)),
    @('finish', "$helper\rt_nrd_finish.hlsl", @('-D', 'NRD_FINISH_SUN', '-D', 'NRD_FINISH_VIEW_Z')))
  foreach ($shader in $shaders) {
    $defines = $shader[2]
    & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_5 -E main -O3 -I "$Nrd\Shaders" @defines -Fo "$testBuild\$($shader[0]).cso" $shader[1]
    if ($LASTEXITCODE -ne 0) { throw "$($shader[0]) failed" }
  }
  # The sun's four slices of the blue noise rt_d3d12.hpp uploads.
  $noise = [IO.File]::ReadAllBytes("$helper\blue_noise\sobol_128x128x12.bin")
  $mask = [byte[]]::new(128 * 128 * 4 * 2)
  [Array]::Copy($noise, $mask, $mask.Length)
  [IO.File]::WriteAllBytes("$testBuild\mask.bin", $mask)
  # The flag's geometry flags are the product's: its own function, cut out.
  $words = [regex]::Matches([IO.File]::ReadAllText("$helper\rt_d3d12.hpp"), '(?s)\n(  static constexpr uint32_t RECORD_MASKED = 1;.+?\n  static constexpr D3D12_RAYTRACING_GEOMETRY_FLAGS GeometryFlags\(.+?\n  \}\r?\n)')
  if ($words.Count -ne 1) { throw "rt_d3d12.hpp must say GeometryFlags once, not $($words.Count) times" }
  [IO.File]::WriteAllText("$testBuild\geometry_flags.inc", $words[0].Groups[1].Value)
  # The helper's own answer to which words the trace gets for cloth, cut out; and with the texture asked for by the colour alone (S11's fault).
  $words = [regex]::Matches([IO.File]::ReadAllText("$helper\rt_d3d12.hpp"), '(?s)\n(    constexpr uint32_t COLOURED = .+?\n    const bool tint_guides = [^\n]+\n)')
  $asked = 'tint_ && (coloured || sun_sheets)'
  if ($words.Count -ne 1 -or -not $words[0].Groups[1].Value.Contains($asked)) { throw 'rt_d3d12.hpp: the words for the sun through cloth not found' }
  [IO.File]::WriteAllText("$testBuild\cloth_words.inc", $words[0].Groups[1].Value)
  [IO.File]::WriteAllText("$testBuild\cloth_words_fault.inc", $words[0].Groups[1].Value.Replace($asked, 'tint_ && coloured'))
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -I $testBuild -I $helper -I (Split-Path $PSScriptRoot) "-imsvc$Nrd\Include" "$PSScriptRoot\tests.cpp" "/Fe:cloth_sigma.exe" /link d3d12.lib dxgi.lib dxguid.lib "$Nrd\_Bin\NRD.lib" "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
  if ($LASTEXITCODE -ne 0) { throw 'Cloth under SIGMA: test compile failed' }
}
if ($CompileOnly) { return }

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_cloth_sigma (GPU, 4K)' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 2 -Lock $Lock
} else {
  "No $lockModule`: the run without the lock."
}
try {
  if ($Pictures -ne '') { New-Item -ItemType Directory -Force -Path $Pictures | Out-Null }
  if ($Part -in 'all', 'cloth') {
    & (Join-Path $testBuild 'cloth_sigma.exe') $testBuild $Bin $Pictures
    if ($LASTEXITCODE -ne 0) { throw 'Cloth under SIGMA: test failed' }
  }
  if ($Part -in 'all', 'skin') {
    & (Join-Path $testBuild 'cloth_sigma.exe') $testBuild $Bin skin
    if ($LASTEXITCODE -ne 0) { throw 'Skin turned from the sun under SIGMA: test failed' }
  }
  if ($Part -in 'all', 'built_in') {
    & (Join-Path $testBuild 'cloth_sigma.exe') $testBuild $Bin built_in
    if ($LASTEXITCODE -ne 0) { throw 'SIGMA without history: test failed' }
  }
  if ($Part -in 'all', 'seen') {
    & (Join-Path $testBuild 'cloth_sigma.exe') $testBuild $Bin seen
    if ($LASTEXITCODE -ne 0) { throw 'The pixels that show an awning: test failed' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
