# NVIDIA's NRD inside the add-on (tests.cpp): nrd_d3d11.hpp with its library (build\downloads\nrd\NRD_d3d11) against the helper's
# nrd_d3d12.hpp with the helper's (NRD_8f54396). The header as it is must pass; each of $mutants, one changed copy, must fail in its row,
# at 640 x 360. amd64, on the graphics card alone, under a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the runs. -Small: D2 at 640 x 360 alone. -Time: the report of
# the denoisers' cost and nothing else, for a quiet card. -Out: the programs' folder. -External: a checkout's external folder.
param([string]$Bin = '', [string]$Nrd = '', [string]$HelperNrd = '', [string]$External = '', [string]$Out = '', [string]$Lock = '',
      [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile, [switch]$NoMutants, [switch]$Small, [switch]$Time)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$addon = Join-Path $root 'src\games\twattila'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_d3d11' }
if ($HelperNrd -eq '') { $HelperNrd = Join-Path $root 'build\downloads\nrd\NRD_8f54396' }
if ($External -eq '') { $External = Join-Path $root 'external' }
$testBuild = if ($Out -ne '') { $Out } else { Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd11' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

# The parts it plays, the row that must fail, what the header says, what the mutant says.
$mutants = @(
  @('2', 'D2', 'if (!dispatch.constantBufferDataMatchesPreviousDispatch && dispatch.constantBufferDataSize != 0) {', 'if (run_.frames == 0) {'),  # constants never updated
  @('2', 'W', 'NrdCamera(cameras.previous_view_projection, {}, ', 'NrdCamera(cameras.view_projection, {}, '),  # last frame's camera is this frame's
  @('2', 'W', '-0.5f * jitter[1]', '0.5f * jitter[1]'),
  @('3', 'D3', 'const PredicateOff predicate_off(context);', ''),
  @('3', 'D3', 'const ComputeBindings<VIEWS, 1, WRITES, SAMPLERS> game_bindings(context);', 'const ComputeBindings<VIEWS, 1, WRITES> game_bindings(context);'),  # one sampler put back
  @('6', 'D6', 'settings.maxStabilizedFrameNum = 0;', ''),
  @('6', 'D6', 'restart || failed_', 'restart'),
  @('8', 'D8', 'constexpr UINT ZEROS[4] = {};', 'static UINT start = 0; start = (start + 0x1100) % 0x7B00; const UINT ZEROS[4] = {start, start, start, start};')  # memory as it comes
)

if (-not $NoCompile) {
  foreach ($entry in @('main', 'mark', 'finish')) {
    $name = if ($entry -eq 'main') { 'scene' } else { $entry }
    & (Join-Path $Bin 'fxc.exe') /nologo /O3 /WX /T cs_5_0 /E $entry /I "$Nrd\Shaders" /Fo "$testBuild\$name.cso" "$PSScriptRoot\scene.hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$name failed" }
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
  & $clang @flags /LD -I $addon -I $PSScriptRoot -I (Split-Path $PSScriptRoot) "-imsvc$HelperNrd\Include" "$PSScriptRoot\helper.cpp" /Fe:helper.dll /link d3d12.lib dxgi.lib dxguid.lib "$HelperNrd\_Bin\NRD.lib" "$HelperNrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
  if ($LASTEXITCODE -ne 0) { throw 'tw_nrd11: helper.dll failed' }
  $text = [IO.File]::ReadAllText((Join-Path $addon 'nrd_d3d11.hpp')).Replace("`r`n", "`n")
  $builds = @(, @('tests', $text))
  if (-not $NoMutants) {
    for ($i = 0; $i -lt $mutants.Count; ++$i) {
      $parts, $row, $before, $after = $mutants[$i]
      if ($text.Split([string[]]@($before), [StringSplitOptions]::None).Count -ne 2) { throw "nrd_d3d11.hpp must say once: $before" }
      $builds += , @("mutant_$i", $text.Replace($before, $after))
    }
  }
  foreach ($build in $builds) {
    $copy = Join-Path $testBuild $build[0]
    New-Item -ItemType Directory -Force -Path $copy | Out-Null
    [IO.File]::WriteAllText((Join-Path $copy 'nrd_d3d11.hpp'), $build[1])
    & $clang @flags /DRENODX_NRD_D3D11=1 -I $copy -I $addon -I $PSScriptRoot -I (Split-Path $PSScriptRoot) "-imsvc$Nrd\Include" "-imsvc$External\reshade" "-imsvc$External\frozen\include" "-imsvc$External\Detours\include" "-imsvc$External\gtl\include" "$PSScriptRoot\tests.cpp" "/Fo:$($build[0]).obj" "/Fe:$($build[0]).exe" /link d3d11.lib dxgi.lib dxguid.lib "$Nrd\_Bin\NRD.lib" "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
    if ($LASTEXITCODE -ne 0) { throw "tw_nrd11: $($build[0]) failed" }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd11 (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the runs without the lock."
}
try {
  if ($Time) {
    & .\tests.exe $testBuild t
    if ($LASTEXITCODE -ne 0) { throw 'tw_nrd11: the report failed' }
    return
  }
  & .\tests.exe $testBuild 123678 $(if ($Small) { 'small' } else { 'whole' })
  $code = $LASTEXITCODE
  $missed = 0
  if (-not $NoMutants) {
    for ($i = 0; $i -lt $mutants.Count; ++$i) {
      $parts, $row, $before, $after = $mutants[$i]
      $said = @(& ".\mutant_$i.exe" $testBuild $parts small)
      if ($LASTEXITCODE -ne 1 -or @($said | Where-Object { $_.StartsWith("FAIL $row ") }).Count -eq 0) {
        ++$missed
        "MUTANT NOT CAUGHT by $row`: $before -> $after"
        $said
      }
    }
    "$($mutants.Count) mutants, $missed not caught"
  }
  if ($code -ne 0 -or $missed -ne 0) { throw 'tw_nrd11 failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
$global:LASTEXITCODE = 0
