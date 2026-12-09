# Smooth Half-Size Particles and Attila's Particles at Half Resolution on the GPU (tests.cpp), once a game: Warhammer
# III against its addon's shaders (build\twwarhammer3.include\embed) and the game's composite from the shader dump
# (bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso, not in the repository: without it the Warhammer III
# test fails), Attila against its addon's (build32\twattila.include\embed; amd64: build\).
# Build both addons first. Run as x86 and amd64; -Time also times the passes at 4K on the device the run uses.
# The exe run holds a shared ticket of tools/tw's GPU lock, -Time the exclusive lock (-Lock: another lock file; '' =
# the default gpu_job.lock ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [switch]$Time, [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_particle_history'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $repairRoot "build\tw_particle_history_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$archBuild = Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })  # this arch's build (R-910)
$games = @(
  @{ Name = 'wh3'; Define = '/DPARTICLE_TEST_WH3'; Include = "$repairRoot\build\twwarhammer3.include"; Arguments = @("$repairRoot\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso") },
  @{ Name = 'attila'; Define = '/DPARTICLE_TEST_ATTILA'; Include = "$archBuild\twattila.include"; Arguments = @() }
)
foreach ($game in $games) {
  $exe = "particle_history_$($game.Name).exe"
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations $game.Define /I $repairRoot /I $game.Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:$exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw "Particle history test compile failed ($($game.Name))" }
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  if ($Time) {
    # GPU timing runs alone.
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_particle_history -Time (GPU)' -Kind exclusive -Lock $Lock
  } else {
    # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_particle_history (GPU)' -Kind shared -SettleS 0 -Lock $Lock
  }
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  foreach ($game in $games) {
    $exe = "particle_history_$($game.Name).exe"
    $arguments = $game.Arguments
    if ($Time) { $arguments += '--time' }
    & (Join-Path $testBuild $exe) @arguments
    if ($LASTEXITCODE -ne 0) { throw "Particle history test failed ($($game.Name))" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
