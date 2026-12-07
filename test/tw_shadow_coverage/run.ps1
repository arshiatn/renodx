# Shadow coverage fallback (tests.cpp; src/games/twattila/shadow_coverage.cs_5_0.hlsl, R-850 O3) on WARP, compiled with the
# build's fxc (build\CMakeCache.txt). amd64. -Gpu: the same cases at 3840 x 2160 on the hardware GPU under a shared
# ticket of tools/tw's GPU lock. -Mutant: each mutant below (the shader with one line broken, compiled from a copy in the
# build folder; the source is not touched) must fail, and fail its named case, on WARP (and with -Gpu on the GPU too).
# 'every level covers' tests g_padding (0 here) so fxc cannot fold the pass away (a constant true crashes it).
param([switch]$Gpu, [switch]$Mutant)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_shadow_coverage'
$testBuild = Join-Path $repairRoot 'build\tw_shadow_coverage_test_amd64'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$fxc = (Select-String -LiteralPath (Join-Path $repairRoot 'build\CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$source = Join-Path $repairRoot 'src\games\twattila\shadow_coverage.cs_5_0.hlsl'
$cso = Join-Path $testBuild 'shadow_coverage.cso'
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
& $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo $cso $source | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'fxc failed: shadow_coverage' }
# Name, the replacements (find -> replace, in order) and the case that must fail.
$mutants = @(
  @{ Name = 'every level covers'; Edits = @(, @('projection.covered = !outside;', 'projection.covered = !outside || g_padding == 0u;')); Case = '2 levels 0 and 1 fail' },
  @{ Name = 'no / game'; Edits = @(, @('(wanted / game)', 'wanted')); Case = '6 patterned tiles' },
  @{ Name = 'band and fade swapped'; Edits = @(@('shadow[34].x', '@FADE@'), @('shadow[34].y', 'shadow[34].x'), @('@FADE@', 'shadow[34].y')); Case = '5 fractional D' },
  @{ Name = 'no / w'; Edits = @(, @('projected.xyz / projected.w', 'projected.xyz')); Case = '1 every level covers' },
  @{ Name = 'no depth range'; Edits = @(, @('fallback_projection.covered && fallback_projection.uvz.z >= 0.f && fallback_projection.uvz.z <= 1.f', 'fallback_projection.covered')); Case = "7 a finer level's depth" },
  @{ Name = 'gathers 1 and 2 swapped'; Edits = @(@('int2(1, -1)', '@GATHER@'), @('int2(-1, 1)', 'int2(1, -1)'), @('@GATHER@', 'int2(-1, 1)')); Case = '6 patterned tiles' }
)

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
# Case 9 includes the add-on's shadow_coverage.hpp: the x64 build's embedded shaders (build\twattila.include).
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build\twattila.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:shadow_coverage.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Shadow coverage test compile failed' }
$exe = Join-Path $testBuild 'shadow_coverage.exe'

if ($Mutant) {
  $text = Get-Content -LiteralPath $source -Raw
  $runs = @(, @())
  if ($Gpu) { $runs += , @('--gpu', '--size', '3840', '2160') }
  $record = $null
  if ($Gpu) {
    Import-Module $lockModule -Force
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shadow_coverage amd64 mutants (GPU, 4K)' -Kind shared
  }
  try {
    $killed = 0
    foreach ($entry in $mutants) {
      $broken = $text
      foreach ($edit in $entry.Edits) {
        if (-not $broken.Contains($edit[0])) { throw "Mutant '$($entry.Name)': '$($edit[0])' was not found" }
        $broken = $broken.Replace($edit[0], $edit[1])
      }
      $mutantSource = Join-Path $testBuild 'shadow_coverage_mutant.cs_5_0.hlsl'
      Set-Content -LiteralPath $mutantSource -Value $broken -Encoding ascii -NoNewline
      $mutantCso = Join-Path $testBuild 'shadow_coverage_mutant.cso'
      & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo $mutantCso $mutantSource | Out-Null
      if ($LASTEXITCODE -ne 0) { throw "fxc failed: mutant '$($entry.Name)'" }
      foreach ($run in $runs) {
        $output = & $exe $mutantCso @run
        $where = if ($run.Count -gt 0) { 'GPU' } else { 'WARP' }
        if ($LASTEXITCODE -eq 0) { throw "Mutant '$($entry.Name)' survived ($where)" }
        if (-not ($output -contains "FAIL: $($entry.Case)")) { throw "Mutant '$($entry.Name)' ($where): case '$($entry.Case)' did not fail" }
        $failed = ($output | Where-Object { $_ -like 'FAIL: *' }) -join '; '
        Write-Host "Mutant '$($entry.Name)' killed ($where) by '$($entry.Case)' ($failed)"
      }
      ++$killed
    }
    Write-Host "Mutants killed: $killed / $($mutants.Count)"
  } finally {
    if ($null -ne $record) { Exit-GpuLock -Record $record }
  }
  return
}
& $exe $cso
if ($LASTEXITCODE -ne 0) { throw 'Shadow coverage test failed (WARP)' }
if ($Gpu) {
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
