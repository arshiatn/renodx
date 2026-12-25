# The game's other builds of Attila's replaced shaders against the game's dumped bytes on the GPU at 3840 x 2160 (tests.cpp): the lit particles
# (particle_vfx_main: vfx00 / vfx01 and every other build twattila/shaders replaces: rows off bit for bit with fog off and on,
# VFX Brightness affine, the rays' sun on smoke (t49) as every shadow test failing, Particle Resolution's half-size layer) and
# the battle fog (battlefog00 and its MSAA build battlefog01: rows at the game's bit for bit, Fog Strength, Fog & Sky
# Smoothing), the rays' captures of draws no trace has shown, and the particles' Shader Model 4 vertex shader against its 5's,
# with CONTROLS.
# -Game: twattila (default) or twthronesofbritannia (its wrappers of every vfx build, of both fog builds and of the captures;
# the same game bytes): every build and the captures must be there.
# -GameShaders: the game's dumped csos (default the game's pack), only read. -Built: the add-on's compiled shaders (default
# build32\<game>.include\embed after a renodx-<game>.addon32 build). -VfxBrightness / -FogStrength: their floats in b13
# (default the game's shared.h: Attila 14 / 88, Thrones 89 / 71). -SmokeTorch: Stronger Torch Light on Smoke's (Attila's shared.h
# alone; -1: none). -TorchOnly: part L alone (one torch on the smoke). -Step build / run: one half. -OutDir: where the test exe is built and run (ATN's
# antivirus-excluded test folder, tools\tw\testbin); else build\. An amd64 exe (the GPU reads the game's 32-bit bytes the same;
# 4K draws need more than a 32-bit address space).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Game = 'twattila', [string]$GameShaders = '', [string]$Built = '', [int]$VfxBrightness = -1, [int]$FogStrength = -2, [int]$SmokeTorch = -2,
      [switch]$TorchOnly, [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [string]$OutDir = '', [string]$Lock = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$attila = ($Game -eq 'twattila')
if ($GameShaders -eq '') { $GameShaders = "D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_${Game}_pack\cso" }
if ($Built -eq '') { $Built = Join-Path $repairRoot "build32\$Game.include\embed" }
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $repairRoot $Built
if ($VfxBrightness -lt 0) { $VfxBrightness = if ($attila) { 14 } else { 89 } }
if ($FogStrength -eq -2) { $FogStrength = if ($attila) { 88 } else { 71 } }
if ($SmokeTorch -eq -2) { $SmokeTorch = if ($attila) { 119 } else { -1 } }
$testRoot = Join-Path $repairRoot 'test\tw_attila_builds'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) 'tw_attila_builds_test_amd64'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:attila_builds.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Attila builds test compile failed' }
}
if ($Step -eq 'build') { return }
if ($TorchOnly) { $env:RENODX_TW_TEST_TORCH = '1' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_attila_builds $Game (GPU)" -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Also kept in last_run_<game>.txt (a failing run's lines survive a caller's pipeline).
  & (Join-Path $testBuild 'attila_builds.exe') $GameShaders $Built $VfxBrightness $FogStrength $SmokeTorch all | Tee-Object -FilePath (Join-Path $testBuild "last_run_$Game.txt")
  if ($LASTEXITCODE -ne 0) { throw 'Attila builds test failed' }
} finally {
  $env:RENODX_TW_TEST_TORCH = $null
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
