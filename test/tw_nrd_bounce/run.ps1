# Light Bounce's screen-space trace through NVIDIA's NRD inside the add-on (tests.cpp): light_bounce_nrd.hpp and nrd\light_bounce_nrd*.hlsl. The
# files as they are must pass; each of $mutants, one changed copy, must fail in its row. amd64, on the graphics card alone, under a shared
# ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the runs. -Frames: folders of recorded frames (camera, light,
# normal and depth.bin at 3840 x 2160; commas between) for P3 beside its own picture. -Out: the programs' folder. -External: a checkout's external folder.
# -Kept: the same for part Q (how much light NRD keeps): its first one for the arm that ships and for Q's faults, which are NOT RUN without.
# -KeptOnly: part Q alone, whole, over all of them, then arm A32 (a program of its own); no faults.
param([string]$Bin = '', [string]$Nrd = '', [string]$MathLib = '', [string]$External = '', [string]$Out = '', [string]$Frames = '', [string]$Kept = '', [string]$Lock = '',
      [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile, [switch]$NoMutants, [switch]$KeptOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$addon = Join-Path $root 'src\games\twattila'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_d3d11' }
if ($MathLib -eq '') { $MathLib = Join-Path $root 'build\downloads\nrd\NRD\_Build\_deps\mathlib-src' }
if ($External -eq '') { $External = Join-Path $root 'external' }
$testBuild = if ($Out -ne '') { $Out } else { Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_bounce' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

$hits = 'hit += countbits(fresh) * REBLUR_FrontEnd_CompressHitDist(delta_length, view_z, hit_parameters, 1.f);'
# The row that must fail, the file, what it says, what the mutant says.
$mutants = @(
  @('P3', 'light_bounce_trace.hlsli', $hits, "if (dot(front, normal) > 0.f && dot(-front, source.normal) > 0.01f) $hits"),  # the distance counted after the back-face test
  @('P3', 'light_bounce_trace.hlsli', 'direction += dot(light, NRD_LUMINANCE) * share * front;', 'direction += light.g * share * front;'),
  @('P3', 'light_bounce_trace.hlsli', '3.f * LB.units_per_metre', '3.f'),  # right in a battle, 25 times too far on the campaign map
  @('P3', 'light_bounce_trace.hlsli', 'mul(direction / luminance, (float3x3)inv_view)', 'direction / luminance'),
  @('P3', 'light_bounce_trace.hlsli', 'if (center.lit_alike && abs(dot(front, center_face)) < 0.1f) continue;', ''),  # a leaf lights itself
  @('P3b', 'nrd\light_bounce_nrd_resolve.hlsl', 'const float2 at = float2(pixel) / LB.scale;', 'const float2 at = max((float2(pixel) + 0.5f) / LB.scale - 0.5f, 0.f);'),  # the rays' place
  @('G', 'nrd\light_bounce_nrd_guides.hlsl', '(before.xy / before.w - now.xy / now.w)', '(now.xy / now.w - before.xy / before.w)'),
  @('G', 'nrd\light_bounce_nrd_guides.hlsl', '(moved / LB.scale)', 'moved'),
  @('G', 'nrd\light_bounce_nrd_guides.hlsl', 'normalize(mul(texel.normal, (float3x3)inv_view))', 'texel.normal'),
  @('G', 'light_bounce_nrd.hpp', 'frame.motion[1], frame.motion[2],', 'frame.motion[2], frame.motion[1],'),
  @('G', 'light_bounce_nrd.hpp', '.motion_depth = (frame.motion_depth ? 1u : 0u)', '.motion_depth = 0u'),  # the shader is not told of the third channel
  @('G', 'nrd\light_bounce_nrd_guides.hlsl', 'before.w - now.w;', 'now.w - before.w;'),  # which way the camera's own change goes
  @('G', 'nrd\light_bounce_nrd_guides.hlsl', 'further = own.z;', ''),
  @('G2', 'nrd\light_bounce_nrd_guides.hlsl', 'g_motion_depth == 0u || ', ''),
  @('H3', 'light_bounce_nrd.hpp', 'screen_motion, frame.motion_depth, settings', 'screen_motion, false, settings'),  # NRD takes the motion for flat
  @('G', 'light_bounce_nrd.hpp', '= frame.cameras->previous_view_projection;', '= frame.cameras->view_projection;'),
  @('H5', 'light_bounce_nrd.hpp', 'nullptr, frame.geometry};', 'frame.geometry, nullptr};'),  # the geometry one slot off
  @('H2', 'light_bounce_nrd.hpp', '(denoised ? denoised_ : traced_)', 'denoised_'),  # no cameras: last frame's light again
  @('H3', 'light_bounce_nrd.hpp', 'frame.index, frame.restart, grid_,', 'frame.index, frame.restart, {grid_[0] / 2, grid_[1] / 2},'),
  @('H3', 'light_bounce_nrd.hpp', 'frame.units_per_metre, quarter_,', '1.f, quarter_,'),
  @('H4', 'light_bounce_nrd.hpp', 'context->CSSetConstantBuffers(CAMERA_SLOT, static_cast<UINT>(game_constants.size()), game_constants.data());', ''),
  @('H5', 'nrd\light_bounce_nrd_texels.hlsl', 'length(geometry.position)', 't_sh0.Load(texel).w'),  # NRD's own alpha
  @('H5', 'nrd\light_bounce_nrd_texels.hlsl', 'BouncePackedSurface(geometry.normal, MaterialId(stencil))', 'float4(BouncePackedNormal(geometry.normal), 0.f, MaterialId(stencil) / 3.f)'),  # the view's axes
  @('H5', 'nrd\light_bounce_nrd_texels.hlsl', 'id.xy * (uint)LB.scale', 'id.xy'),
  @('H5', 'nrd\light_bounce_nrd_texels.hlsl', 'MaterialId(stencil)', '0.f'),
  @('H1', 'light_bounce_nrd.hpp', 'frame.units_per_metre, screen_motion, frame.motion_depth, settings, error);', 'frame.units_per_metre, screen_motion, frame.motion_depth, [&] { nrd::ReblurSettings off = settings; off.diffusePrepassBlurRadius = off.minBlurRadius = off.maxBlurRadius = 0.f; return off; }(), error);'),  # no passes over neighbours
  @('D3', 'light_bounce_nrd.hpp', '(frame.msaa ? resolve_msaa_ : resolve_)', 'resolve_'),
  @('T', 'light_bounce_nrd.hpp', 'settings.diffusePrepassBlurRadius = 0.f;', 'settings.specularPrepassBlurRadius = 0.f;'),
  @('V', 'light_bounce_nrd.hpp', 'NRD_LIGHT_SECONDS, NRD_RESOLVED_LOBE_FACTOR);', 'NRD_OCCLUSION_SECONDS, 1.f);'),  # the occlusion's call
  @('C', 'light_bounce_nrd.hpp', '{denoiser_.Add(nrd::ResourceType::IN_DIFF_SH0, LIGHT, true), denoiser_.Add(nrd::ResourceType::IN_DIFF_SH1, LIGHT, true)}', '{denoiser_.Add(nrd::ResourceType::IN_DIFF_SH1, LIGHT, true), denoiser_.Add(nrd::ResourceType::IN_DIFF_SH0, LIGHT, true)}'),
  @('W', 'light_bounce_nrd.hpp', '{denoiser_.Add(nrd::ResourceType::IN_DIFF_SH0, LIGHT, true), denoiser_.Add(nrd::ResourceType::IN_DIFF_SH1, LIGHT, true)}', '{denoiser_.Add(nrd::ResourceType::IN_DIFF_SH1, LIGHT, true), denoiser_.Add(nrd::ResourceType::IN_DIFF_SH0, LIGHT, true)}'),
  @('O', 'tests.cpp', 'left_of(no_light, 0.0)', 'left_of(light, 0.0)'),
  @('H', 'light_bounce_nrd.hpp', 'NRD_LIGHT_SECONDS, NRD_RESOLVED_LOBE_FACTOR', '0.5f, NRD_RESOLVED_LOBE_FACTOR')  # half as long a history again
)
$keptRows = 'V', 'C', 'O', 'H', 'W'  # parts Q and W: with -Kept's first frame
$keptFrames = @($Kept.Split(',', [StringSplitOptions]::RemoveEmptyEntries))

function Invoke-Fxc([string]$Tree, [string]$Target, [string]$Entry, [string]$Source, [string[]]$Output) {
  & (Join-Path $Bin 'fxc.exe') /nologo /O3 /WX /Qstrip_reflect /Qstrip_debug /T $Target /E $Entry /I $Tree /I "$Nrd\Shaders" /I $MathLib @Output $Source | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "$Source ($Entry) failed" }
}

function Set-Text([string]$Path, [object[]]$Swaps) {
  $text = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
  foreach ($swap in $Swaps) {
    if ($text.Split([string[]]@($swap[0]), [StringSplitOptions]::None).Count -ne 2) { throw "$Path must say once: $($swap[0])" }
    $text = $text.Replace($swap[0], $swap[1])
  }
  [IO.File]::WriteAllText($Path, $text)
}

function Copy-Tree([string]$Tree) {
  New-Item -ItemType Directory -Force -Path (Join-Path $Tree 'nrd') | Out-Null
  Get-ChildItem -LiteralPath $addon -File | Where-Object { $_.Name -match '\.(hlsli?|h)$' -or $_.Name -eq 'light_bounce_nrd.hpp' } | Copy-Item -Destination $Tree
  Get-ChildItem -LiteralPath (Join-Path $addon 'nrd') -File | Copy-Item -Destination (Join-Path $Tree 'nrd')
  Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'tests.cpp') -Destination $Tree
}

if (-not $NoCompile) {
  # P3's own trace: one sector of one slice a pass (b8), its ray's light, direction and distance packed as NVIDIA packs a ray. What the two
  # traces would share and get wrong together comes another way: the distance's parameters from the test, the direction's turn from the
  # view matrix, the view depth from the place in the world's axes.
  $lab = Join-Path $testBuild 'lab'
  Copy-Tree $lab
  $ray = '((slice == lab_ray.x) ? (1u << lab_ray.y) : 0u)'
  Set-Text (Join-Path $lab 'light_bounce_trace.hlsli') @(
    @('// With its levels (light_bounce_levels).', "cbuffer lab : register(b8) { uint2 lab_ray; float3 lab_hit; }`n"),
    @('float3(3.f * LB.units_per_metre, 0.1f, 20.f)', 'lab_hit'),
    @('const float view_z = abs(center.position.z);', 'const float view_z = dot(mul(center.position, (float3x3)inv_view), view._m02_m12_m22);'),
    @('mul(direction / luminance, (float3x3)inv_view)', '(direction.x * view._m00_m10_m20 + direction.y * view._m01_m11_m21 + direction.z * view._m02_m12_m22) / luminance'),
    @('uint fresh = covered & ~occluded;', "uint fresh = covered & ~occluded & $ray;"),
    @('hit += countbits(~occluded) * miss;', "hit += countbits(~occluded & $ray) * miss;"),
    @('bounce /= slices;', 'bounce *= (float)BITMASK_SECTORS;'),
    @('direction /= slices;', 'direction *= (float)BITMASK_SECTORS;'),
    @('hit /= BITMASK_SECTORS * slices;', '')
  )
  Invoke-Fxc $lab 'ps_5_0' 'main' "$lab\nrd\light_bounce_nrd_trace.hlsl" @('/Fo', "$testBuild\lab.cso")
  foreach ($pass in @(@('vs', 'vs_5_0', 'light_bounce_vs.vs_5_0'), @('prepare', 'ps_5_0', 'light_bounce_prepare.ps_5_0'), @('planes', 'ps_5_0', 'light_bounce_planes.ps_5_0'), @('levels', 'ps_5_0', 'light_bounce_levels_texel.ps_5_0'))) {
    & (Join-Path $Bin 'fxc.exe') /nologo /O3 /T $pass[1] /E main /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /Fo "$testBuild\$($pass[0]).cso" "$addon\$($pass[2]).hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$($pass[2]) failed" }
  }
  Invoke-Fxc $addon 'ps_5_0' 'draw' "$PSScriptRoot\scene.hlsl" @('/Fo', "$testBuild\draw.cso")
  Invoke-Fxc $addon 'ps_5_0' 'watch' "$PSScriptRoot\scene.hlsl" @('/Fo', "$testBuild\watch.cso")
  Invoke-Fxc $addon 'cs_5_0' 'judge' "$PSScriptRoot\scene.hlsl" @('/Fo', "$testBuild\judge.cso")

  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $builds = @(@('tests', @()), @('tests_32', @()))
  if (-not $NoMutants) {
    for ($i = 0; $i -lt $mutants.Count; ++$i) { $builds += , @("mutant_$i", $mutants[$i]) }
  }
  foreach ($build in $builds) {
    $tree = Join-Path $testBuild $build[0]
    Copy-Tree $tree
    if ($build[1].Count -ne 0) {
      $row, $file, $before, $after = $build[1]
      Set-Text (Join-Path $tree $file) @(, @($before, $after))
    }
    $defines = @()
    if ($build[0] -eq 'tests_32') {
      # Arm A32: every 16-bit float store of light, NRD's pools and ours, a 32-bit one.
      $defines = @('/DTW_NRD_BOUNCE_32=1')
      foreach ($header in 'nrd_d3d11.hpp', 'nrd_settings.hpp') { Copy-Item -LiteralPath (Join-Path $addon $header) -Destination $tree }
      Set-Text (Join-Path $tree 'nrd_settings.hpp') @(@('DXGI_FORMAT_R16_FLOAT,', 'DXGI_FORMAT_R32_FLOAT,'), @('DXGI_FORMAT_R16G16B16A16_FLOAT,', 'DXGI_FORMAT_R32G32B32A32_FLOAT,'))
      Set-Text (Join-Path $tree 'light_bounce_nrd.hpp') @(, @('LIGHT = DXGI_FORMAT_R16G16B16A16_FLOAT;', 'LIGHT = DXGI_FORMAT_R32G32B32A32_FLOAT;'))
    }
    foreach ($shader in Get-ChildItem -LiteralPath (Join-Path $tree 'nrd') -Filter '*.hlsl') {
      Invoke-Fxc $tree $(if ($shader.BaseName.EndsWith('_trace')) { 'ps_5_0' } else { 'cs_5_0' }) 'main' $shader.FullName @('/Vn', "__$($shader.BaseName)", '/Fh', "$tree\nrd\$($shader.BaseName).h")
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 '-Wno-deprecated-declarations' /DRENODX_NRD_D3D11=1 @defines -I $tree "-imsvc$tree\nrd" -I $addon -I (Split-Path $PSScriptRoot) "-imsvc$Nrd\Include" "-imsvc$External\reshade" "-imsvc$External\frozen\include" "-imsvc$External\Detours\include" "-imsvc$External\gtl\include" "$tree\tests.cpp" "/Fo:$($build[0]).obj" "/Fe:$($build[0]).exe" /link d3d11.lib dxgi.lib dxguid.lib "$Nrd\_Bin\NRD.lib" "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
    if ($LASTEXITCODE -ne 0) { throw "tw_nrd_bounce: $($build[0]) failed" }
  }
}
if ($CompileOnly) { return }

Set-Location -LiteralPath $testBuild
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The runs under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_bounce (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the runs without the lock."
}
try {
  if ($KeptOnly) {
    if ($keptFrames.Count -eq 0) { throw '-KeptOnly needs -Kept' }
    $code = 0
    foreach ($program in 'tests', 'tests_32') {
      & ".\$program.exe" $testBuild '--q' @keptFrames
      $code = [Math]::Max($code, [Math]::Abs($LASTEXITCODE))
    }
    if ($code -ne 0) { throw 'tw_nrd_bounce failed' }
    $global:LASTEXITCODE = 0
    return
  }
  & .\tests.exe $testBuild @($Frames.Split(',', [StringSplitOptions]::RemoveEmptyEntries))
  $code = $LASTEXITCODE
  if ($keptFrames.Count -ne 0) {
    & .\tests.exe $testBuild '--q' '--a' $keptFrames[0]
    $code = [Math]::Max([Math]::Abs($code), [Math]::Abs($LASTEXITCODE))
  }
  $missed = 0
  $notRun = 0
  if (-not $NoMutants) {
    for ($i = 0; $i -lt $mutants.Count; ++$i) {
      $row, $file, $before, $after = $mutants[$i]
      $arguments = @($testBuild)
      if ($row -in $keptRows) {
        if ($keptFrames.Count -eq 0) {
          ++$notRun
          "MUTANT NOT RUN ($row needs -Kept): $before -> $after"
          continue
        }
        $arguments += '--q', '--a', $keptFrames[0]
      }
      $said = @(& ".\mutant_$i.exe" @arguments)
      if ($LASTEXITCODE -ne 1 -or @($said | Where-Object { $_.StartsWith("FAIL $row ") }).Count -eq 0) {
        ++$missed
        "MUTANT NOT CAUGHT by $row`: $before -> $after"
        $said
      }
    }
    "$($mutants.Count) mutants, $missed not caught, $notRun not run"
  }
  if ($code -ne 0 -or $missed -ne 0) { throw 'tw_nrd_bounce failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
$global:LASTEXITCODE = 0
