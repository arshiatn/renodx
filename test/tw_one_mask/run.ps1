# One visibility mask for GT-VBAO and GT-VBGI (R-745, tests.cpp T1) at 4K on the graphics card, under a shared ticket.
# Exit 0: the form passes. Today's two passes must FAIL (exit 1) with every control ok; exit 3: nothing judged. -One: the one march's form.
# -Faults: the one march with each planted fault of tests.cpp's FAULTS (its shaders alone changed); exit: how many were not seen in their row.
# -Frames <folder> -Takes a,b: recorded frames beside the made scenes (<take>\camera.bin, depth.bin, normal.bin).
# RENODX_TW_TEST_STEP=build: compiled, not run. -SkipBuild: the built one again.
# Needs NVIDIA's NRD, its shader headers alone (build\downloads\nrd), for the trace the Denoiser NRD has of its own.
param([string]$OutDir = '', [string]$Frames = '', [string[]]$Takes = @(), [switch]$SkipBuild, [switch]$NoLock, [switch]$One, [switch]$Faults)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder.
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_one_mask' }
$shaders = Join-Path $OutDir 'cso'
$exe = Join-Path $OutDir 'one_mask.exe'
if (-not $SkipBuild) {
  New-Item -ItemType Directory -Force -Path $shaders | Out-Null
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  # PowerShell 5.1 turns a native tool's stderr into errors under 'Stop': judged by exit codes.
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot `
    (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$exe" /link d3d11.lib d3dcompiler.lib dxguid.lib dxgi.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'One mask test compile failed' }
  & $exe --compile (Join-Path $repairRoot 'src\games\twattila') $shaders 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'One mask test: the shaders were not compiled' }
  $games = Join-Path $repairRoot 'src\games\twattila'
  $nrd = Join-Path $repairRoot 'build\downloads\nrd'
  $nrdTrace = Join-Path $shaders 'light_bounce_nrd_trace.ps_5_0.cso'
  # As the build's line (CMakeLists.txt).
  & (Join-Path $repairRoot 'bin\fxc.exe') /nologo /O3 /WX /T ps_5_0 /E main /I "$nrd\NRD_94d2fa2_d3d11\Shaders" /I "$nrd\NRD\_Build\_deps\mathlib-src" /Fo $nrdTrace "$games\nrd\light_bounce_nrd_trace.hlsl" 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'One mask test: NRD''s trace was not compiled' }
  if ($Faults) {
    foreach ($line in @(& $exe --faults)) {
      $name = ($line -split ' ')[0]
      New-Item -ItemType Directory -Force -Path (Join-Path $OutDir "cso_$name") | Out-Null
      & $exe --compile (Join-Path $repairRoot 'src\games\twattila') (Join-Path $OutDir "cso_$name") $name 2>&1 | ForEach-Object { "$_" }
      if ($LASTEXITCODE -ne 0) { throw "One mask test: fault $name was not compiled" }
      Copy-Item -Force -LiteralPath $nrdTrace -Destination (Join-Path $OutDir "cso_$name")  # the faults are the one march's
    }
  }
  $ErrorActionPreference = 'Stop'
}
if ($Faults) {
  $unseen = 0
  foreach ($line in @(& $exe --faults)) {
    $name, $row = $line -split ' '
    $said = @(Invoke-OnCard $exe @((Join-Path $OutDir "cso_$name"), '--one') -Minutes 4 -VramGb 3 -RamGb 4 -NoLock:$NoLock)
    $code = $LASTEXITCODE
    if ($env:RENODX_TW_TEST_STEP -eq 'build') { continue }
    $failed = @($said -match "^$row one, .*: FAIL ").Count
    "$name`: exit $code, $failed lines of $row failed: $(if ($code -eq 1 -and $failed -ne 0) { 'CAUGHT' } else { ++$unseen; 'MISSED' })"
    if ($code -ne 1 -or $failed -eq 0) { $said }
  }
  exit $unseen
}
$arguments = @($shaders)
if ($One) { $arguments += '--one' }
$Takes = @($Takes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Frames -ne '' -and $Takes.Count -ne 0) { $arguments += @('--frames', $Frames) + $Takes }
Invoke-OnCard $exe $arguments -Minutes 4 -VramGb 3 -RamGb 4 -NoLock:$NoLock
exit $LASTEXITCODE
