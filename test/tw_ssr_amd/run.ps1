# AMD's screen-space reflections in Attila (R-2815 S2; tests.cpp: its bars P0-P4, P6 and what must fail).
# Needs a twattila build's include folder (-Include, by default build\twattila.include), AMD's own files as they came (-Intersect: the
# FidelityFX SDK v1.1.4's ffx_sssr_intersect.h; -Common: the SSSR 1.3 sample's Common.hlsl) and the game's own shaders
# (-GameShaders, the pack's .cso dump; never in the repository). 3840 x 2160, on the card under a shared ticket of tools\tw's GPU
# lock (never WARP); -NoLock: the caller holds it. -BuildOnly, then -NoBuild: apart. -Time: no bars, the passes' cost.
# Two programs: the test, and the same with the host's faults (planted.exe: copies of ssr_amd.hpp and ssr_nvidia.hpp with tw_fault_switch.hpp's
# PLANTED; never in src), of which every one has to be caught at its own bar.
param([string]$Include = '', [string]$OutDir = '', [string]$Intersect = '', [string]$Common = '',
  [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [switch]$Time, [switch]$NoLock, [switch]$NoBuild, [switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Include -eq '') { $Include = Join-Path $root 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'tw\testbin\tw_ssr_amd' }
if ($Intersect -eq '') { $Intersect = Join-Path $tools 'refcode\ffx_sssr_1126\sdk_ffx_sssr_intersect_v1.1.4.h' }
if ($Common -eq '') { $Common = Join-Path $tools 'refcode\ffx_sssr_1126\Common.hlsl' }
$external = Join-Path $root 'external'
$buildLock = Join-Path $tools 'tw\lab\build_lock.py'
foreach ($path in @((Join-Path $Include 'embed\ssr_amd_intersect.h'), $Intersect, $Common, $buildLock, $GameShaders)) {
  if (-not (Test-Path -LiteralPath $path)) { throw "missing $path" }
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'ssr_amd.exe'
$plantedExe = Join-Path $OutDir 'planted.exe'
# name, the text found once in ssr_amd.hpp, what stands there instead, the bar that has to fail
$clear = '      for (const auto& texture : *pair) native->ClearUnorderedAccessViewFloat('
$faults = @(
  @('surfaces_left', 'if (PLANTED(surfaces_left) && !camera_cut::frame_cut.load() && (pair == &objects.depth || pair == &objects.normals || pair == &objects.roughness)) continue;', 'P4 the history'),
  @('lights_left', 'if (PLANTED(lights_left) && (pair == &objects.radiance || pair == &objects.variance)) continue;', 'P4 the history'))
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  $faultRoot = Join-Path $OutDir 'fault_src'
  New-Item -ItemType Directory -Force -Path (Join-Path $faultRoot 'src\games\twattila') | Out-Null
  foreach ($name in 'ssr_amd.hpp', 'ssr_nvidia.hpp') {
    $text = [IO.File]::ReadAllText((Join-Path $root "src\games\twattila\$name")).Replace("`r`n", "`n")
    if ($name -eq 'ssr_amd.hpp') {
      if ($text.Split([string[]]@($clear), [StringSplitOptions]::None).Count -ne 2) { throw 'the line of the faults is not once in ssr_amd.hpp' }
      $text = $text.Replace($clear, (@($faults | ForEach-Object { '      ' + $_[1] }) + $clear) -join "`n")
    }
    [IO.File]::WriteAllText((Join-Path $faultRoot "src\games\twattila\$name"), $text.Replace('#include "./', '#include "src/games/twattila/').Replace('#include "../../', '#include "src/'))
  }
  foreach ($program in @($exe, @()), @($plantedExe, @("/I$faultRoot", '/FI', "$root\test\tw_fault_switch.hpp"))) {
    $front = $program[1]
    & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj `
      /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @front /I $root /I $Include /I "$external\reshade" `
      /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$($program[0])" `
      /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
      d3dcompiler.lib dxguid.lib | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "tests.cpp did not build ($($program[0]))" }
  }
}
if ($BuildOnly) { exit 0 }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ssr_amd (GPU)' -Kind shared -SettleS 0 -NeedVramGb 6 -NeedRamGb 8
}
try {
  $mode = @(if ($Time) { 'time' })
  & $exe $root $Intersect $Common $GameShaders @mode | Tee-Object -FilePath (Join-Path $OutDir $(if ($Time) { 'last_time.txt' } else { 'last_run.txt' }))
  $code = $LASTEXITCODE
  if (-not $Time) {
    foreach ($fault in $faults) {
      $said = @(& $plantedExe $root $Intersect $Common $GameShaders life --planted $fault[0])
      $caught = @($said -match "^FAIL $($fault[2])").Count -gt 0
      if (-not $caught) { ++$code }
      "$(if ($caught) { 'PASS' } else { 'FAIL' }) planted $($fault[0]): $(@($said -match '^FAIL') -join ' | ')" | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt') -Append
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($code -ne 0) { throw "SSR AMD: failed ($code)" }
'SSR AMD: passed'
