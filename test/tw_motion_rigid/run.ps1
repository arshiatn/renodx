# Rigid objects' motion by place and the word "known / not known" (tests.cpp: the bars), through object_motion.hpp and this
# tree's shader files, 3840 x 2160. Needs the game's shader dump (bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso,
# not in the repository). Two exes in tools\tw\testbin\tw_motion_rigid (the maintainer's excluded folder): this tree's
# header, and a copy of it with 8 constants rings (T-RING's CONTROL).
# The GPU run holds a shared ticket of tools/tw's GPU lock; -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock; -NoLock:
# the caller holds the lock already. -Parts: only these (tests.cpp main, "word,old"). Below 7 GB of free RAM it stops.
# -Step build: the two exes alone (through the build queue), run: what is built.
param([switch]$Warp, [switch]$NoLock, [string]$Parts = 'all', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_motion_rigid'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$twattila = Join-Path $repairRoot 'src\games\twattila'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $testBuild
  $header = [IO.File]::ReadAllText((Join-Path $twattila 'object_motion.hpp'))
  $rings = 'constexpr size_t MOTION_RINGS = 64;'
  if (([regex]::Matches($header, [regex]::Escape($rings))).Count -ne 1) { throw "object_motion.hpp has no single '$rings'" }
  $changed = Join-Path $testBuild 'eight_rings\src\games\twattila'
  New-Item -ItemType Directory -Force -Path $changed | Out-Null
  [IO.File]::WriteAllText((Join-Path $changed 'object_motion.hpp'), $header.Replace($rings, 'constexpr size_t MOTION_RINGS = 8;'))
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
  $includes = @('/I', $repairRoot, '/I', $twattila, '/I', "$repairRoot\external\reshade", '/I', "$repairRoot\external\frozen\include", '/I', "$repairRoot\external\Detours\include", '/I', "$repairRoot\external\gtl\include")
  $libraries = @('/link', '/OPT:REF', '/OPT:ICF', 'user32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib')
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @includes "$PSScriptRoot\tests.cpp" /Fe:motion_rigid.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'motion rigid test compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags /I (Join-Path $testBuild 'eight_rings') @includes "$PSScriptRoot\tests.cpp" /Fe:motion_rigid_eight.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'motion rigid control compile failed' }
}
if ($Step -eq 'build') { return }
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 7168) { throw "only $free MB free RAM (7168 needed)" }
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_motion_rigid (GPU)' -Kind shared -SettleS 0
}
try {
  $dump = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso'
  & (Join-Path $testBuild 'motion_rigid.exe') $twattila $dump $Parts
  $first = $LASTEXITCODE
  & (Join-Path $testBuild 'motion_rigid_eight.exe') $twattila $dump rings
  $second = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($first -ne 0 -or $second -ne 0) { throw "motion rigid test failed (exits $first, $second)" }
'MOTION RIGID: every row PASS'
