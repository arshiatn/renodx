# Shadow coverage fallback (tests.cpp; src/games/twattila/shadow_coverage.cs_5_0.hlsl, R-850 O3) on WARP, compiled with the
# build's fxc (build\CMakeCache.txt). amd64. -Gpu: the same cases at 3840 x 2160 on the hardware GPU under a shared
# ticket of tools/tw's GPU lock. -Mutant: the shader with its coverage test broken (every level covers) must fail the
# WARP cases (compiled from a copy in the build folder; the source is not touched).
param([switch]$Gpu, [switch]$Mutant)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_shadow_coverage'
$testBuild = Join-Path $repairRoot 'build\tw_shadow_coverage_test_amd64'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$fxc = (Select-String -LiteralPath (Join-Path $repairRoot 'build\CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$source = Join-Path $repairRoot 'src\games\twattila\shadow_coverage.cs_5_0.hlsl'
$cso = Join-Path $testBuild 'shadow_coverage.cso'
& $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo $cso $source | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'fxc failed: shadow_coverage' }
if ($Mutant) {
  $text = Get-Content -LiteralPath $source -Raw
  $broken = $text.Replace('projection.covered = !outside;', 'projection.covered = true;')
  if ($broken -eq $text) { throw 'Mutant: the coverage line was not found' }
  $mutantSource = Join-Path $testBuild 'shadow_coverage_mutant.cs_5_0.hlsl'
  Set-Content -LiteralPath $mutantSource -Value $broken -Encoding ascii -NoNewline
  $cso = Join-Path $testBuild 'shadow_coverage_mutant.cso'
  & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo $cso $mutantSource | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'fxc failed: the mutant' }
}

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot "$testRoot\tests.cpp" /Fe:shadow_coverage.exe /link d3d11.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'Shadow coverage test compile failed' }

$exe = Join-Path $testBuild 'shadow_coverage.exe'
if ($Mutant) {
  & $exe $cso
  if ($LASTEXITCODE -eq 0) { throw 'Mutant survived: the cases passed with the coverage test broken' }
  Write-Host 'Mutant killed: the cases fail with the coverage test broken'
  return
}
& $exe $cso
if ($LASTEXITCODE -ne 0) { throw 'Shadow coverage test failed (WARP)' }
if ($Gpu) {
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  Import-Module $lockModule -Force
  # A test, no timing: a shared ticket.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shadow_coverage amd64 (GPU, 4K)' -Kind shared
  try {
    & $exe $cso --gpu --size 3840 2160
    if ($LASTEXITCODE -ne 0) { throw 'Shadow coverage test failed (GPU, 4K)' }
  } finally {
    Exit-GpuLock -Record $record
  }
}
