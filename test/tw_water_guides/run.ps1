# What Ray Reconstruction gets for Attila's water (R-2405, R-2420; tests.cpp: its bars B1-B19 and must-fail arms M1-M20).
# Builds tests.cpp twice: against this tree, and against -Base (by default the src folders of 253518fd9, the water guides' own: git archive of
# src\games\twattila, src\utils, src\shaders, src\mods) for "off" mode alone, whose digests (the denoiser over 4 frames,
# both marches, no Ray Reconstruction) must be equal. Both take -Include's shader headers; the one the base names and this tree
# no longer has (the leaves' atlas) is an empty stand-in.
# Needs a twattila build's include folder (-Include, by default build\twattila.include) and the game's own shaders
# (-GameShaders, the pack's .cso dump: B9 draws four of them; never in the repository). Programs and the base's two
# shaders in -OutDir (by default the maintainer's excluded folder tools\tw\testbin\tw_water_guides\<worktree>). 3840 x 2160; on the
# card under a shared ticket of tools\tw's GPU lock (about 2 min; never WARP); -NoLock: the caller holds it. -BuildOnly, then -NoBuild: apart.
# Part F (R-2586, the battle fog over the colour guides) runs behind them, in four starts of the program: its switch is read once. The fourth is
# part S (R-3741, RTX Remix's factor on the shine guide).
# -Fog: part F alone (no base build). -Weathers: the table of the game's weathers it takes 64 of (never in the repository).
# -BuildOnly, then -NoBuild: no place in the build queue is held while the run waits for the card.
# -Time <rounds>: no bars, the added passes' GPU time, alone (an exclusive ticket). Builds go through tools\tw's build queue. Peak memory: the program's last line.
param([string]$Base = '', [string]$Include = '', [string]$OutDir = '', [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [int]$Time = 0, [switch]$NoLock, [switch]$NoBuild, [switch]$BuildOnly, [switch]$Fog, [string]$Weathers = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Base -eq '') { $Base = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\water_guides\base_src_253518fd9' }
if ($Weathers -eq '') { $Weathers = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\guid\work\env_colour.tsv' }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_water_guides') (Split-Path -Leaf $repairRoot) }
$external = Join-Path $repairRoot 'external'
$buildLock = Join-Path $tools 'lab\build_lock.py'
foreach ($path in @((Join-Path $Base 'src\games\twattila\ssr_hiz.hpp'), (Join-Path $Include 'embed\aa_rr_guides_last.h'), $Weathers, $buildLock)) {
  if (-not (Test-Path -LiteralPath $path)) { throw "missing $path" }
}
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $OutDir 'base_cso') | Out-Null
Set-Location -LiteralPath $OutDir

# `$Root`: the src folders' root first, then this tree (the test's headers).
function Build-Test([string]$Root, [string]$Exe, [string[]]$Define) {
  & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj `
    /DNOMINMAX /DWIN32=1 @Define -Wno-deprecated-declarations /I $Root /I $repairRoot /I $Include /I "$external\reshade" `
    /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$Exe" `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
    d3dcompiler.lib dxguid.lib | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "tests.cpp did not build ($Exe)" }
}
$newExe = Join-Path $OutDir 'water_guides.exe'
$baseExe = Join-Path $OutDir 'water_guides_base.exe'
$nrdExe = Join-Path $OutDir 'water_guides_shine_under_nrd.exe'
if (-not $NoBuild) {
  $held = @(Select-String -LiteralPath (Join-Path $repairRoot 'src\games\twattila\anti_aliasing.hpp') -Pattern 'inline void KeepWaterBed\(').Count
  if (-not $held) { throw 'anti_aliasing.hpp has no KeepWaterBed: B3, B6, B9-B11, B14, B15 can not run' }
  Build-Test $repairRoot $newExe @('/DTW_WATER_GUIDES_HELD=1')
  # Part S's planted fault in the add-on's own code: the factor laid without asking whether Ray Reconstruction was refused.
  $twattila = 'src\games\twattila'
  $aa = [IO.File]::ReadAllText((Join-Path $repairRoot "$twattila\anti_aliasing.hpp"))
  $asked = 'runtime.settings.shine_detail && !dlaa_bridge::bridge.rr_refused;'
  if (-not $aa.Contains($asked)) { throw 'the question for a refused Ray Reconstruction is not in anti_aliasing.hpp' }
  $fault = Join-Path $OutDir 'fault'
  New-Item -ItemType Directory -Force -Path (Join-Path $fault $twattila) | Out-Null
  Copy-Item -Path (Join-Path $repairRoot "$twattila\*.hpp") -Destination (Join-Path $fault $twattila) -Force
  [IO.File]::WriteAllText((Join-Path $fault "$twattila\anti_aliasing.hpp"), $aa.Replace($asked, 'runtime.settings.shine_detail;'))
  Build-Test $fault $nrdExe @('/DTW_WATER_GUIDES_HELD=1', '/I', (Join-Path $repairRoot $twattila))
}
if (-not $NoBuild -and -not $Fog) {
  # The base's rt_core names a shader this tree no longer embeds; "off" makes no ray shader, so the name alone is enough.
  $gone = Join-Path $OutDir 'base_embeds.hpp'
  Set-Content -LiteralPath $gone -Encoding ascii -Value @('#pragma once', '#include <cstdint>', '#include <span>', 'inline constexpr std::span<const std::uint8_t> __rt_atlas = {};')
  Build-Test $Base $baseExe @('/DTW_WATER_GUIDES_BASE=1', "/FI$gone")
  foreach ($shader in 'ssr00_0x66006BEA', 'ssr01_0x47D75349') {
    $cso = Join-Path $OutDir "base_cso\$($shader.Substring(6)).cso"
    & 'D:\Dev\renodx\bin\fxc.exe' (Join-Path $Base "src\games\twattila\shaders\$shader.ps_5_0.hlsl") /nologo /T ps_5_0 /E main /O3 /Gec /Qstrip_reflect `
      /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /Fo $cso | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$shader (the base's) did not compile" }
  }
}
if ($BuildOnly) { exit 0 }

$record = $null
$failed = @()
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = $(if ($Time) { Enter-GpuLock -Script $PSCommandPath -Note 'tw_water_guides (GPU time)' }
              else { Enter-GpuLock -Script $PSCommandPath -Note 'tw_water_guides (GPU)' -Kind shared -SettleS 0 -NeedVramGb 6 -NeedRamGb 9 })
}
try {
  if ($Time) {
    & $newExe $repairRoot (Join-Path $OutDir 'base_cso') $GameShaders 'time' $Time | Tee-Object -FilePath (Join-Path $OutDir 'last_time.txt')
    if ($LASTEXITCODE -ne 0) { throw "tests.exe: exit $LASTEXITCODE" }
    & $newExe $repairRoot (Join-Path $OutDir 'base_cso') $GameShaders 'fog_time' $Weathers | Tee-Object -FilePath (Join-Path $OutDir 'last_fog_time.txt')
    if ($LASTEXITCODE -ne 0) { throw "tests.exe fog_time: exit $LASTEXITCODE" }
    return
  }
  foreach ($mode in 'fog', 'fog_gray', 'fog_off', 'fog_shine') {
    & $newExe $repairRoot (Join-Path $OutDir 'base_cso') $GameShaders $mode $Weathers | Tee-Object -FilePath (Join-Path $OutDir "last_$mode.txt")
    if ($LASTEXITCODE -ne 0) { $failed += "tests.exe $mode`: exit $LASTEXITCODE" }
  }
  $red = @(& $nrdExe $repairRoot (Join-Path $OutDir 'base_cso') $GameShaders 'fog_shine' $Weathers | Where-Object { "$_" -match '^FAIL' })
  if ($red.Count -ne 1 -or "$($red[0])" -notmatch 'S4 Ray Reconstruction refused') { $failed += "the factor under NRD too: $($red.Count) red lines, not its own alone" } else { "arm the factor under NRD too: caught at its line (S4)" }
  if (-not $Fog) {
    & $newExe $repairRoot (Join-Path $OutDir 'base_cso') $GameShaders | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
    if ($LASTEXITCODE -ne 0) { $failed += "tests.exe: exit $LASTEXITCODE" }
    $new = @(& $newExe 'off' | Where-Object { $_ -match '^OFF ' })
    $old = @(& $baseExe 'off' | Where-Object { $_ -match '^OFF ' })
    $same = @(0..7 | Where-Object { $new[$_] -and $new[$_] -eq $old[$_] }).Count
    $distinct = @($new | ForEach-Object { ($_ -split ': ')[1] } | Sort-Object -Unique).Count
    "B8 off mode: $same of 8 digests equal to the base's ($($new.Count) and $($old.Count) lines, $distinct different ones)"
    if ($same -ne 8 -or $new.Count -ne 8 -or $old.Count -ne 8 -or $distinct -lt 4) { $failed += 'B8 off mode differs from the base' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed.Count) {
  $failed | ForEach-Object { "FAIL $_" }
  throw 'WATER GUIDES: failed'
}
'WATER GUIDES: passed'
