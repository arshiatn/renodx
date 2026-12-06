# The environment_specular_light replacements (twattila/shaders/ssr00-07: Shader Model 5, 4 / 4.1 and the game's MSAA;
# Thrones of Britannia's include them) against the game's shaders on the GPU (tests.cpp): 100% the game's, 50% bit for
# bit 100% in the view's part, CONTROLS the game's at 50% and SSR Quality 2; ssr00 / ssr01 with Ray-Traced Specular
# Occlusion: one occlusion a reflection. -Game: twthronesofbritannia (default) or twattila (the same game bytes, each
# add-on's build and settings). -GameShaders: the folder of the game's dumped csos, only read; default the game's pack.
# -Built: the add-on's compiled shaders (default build32\<game>.include\embed after a renodx-<game>.addon32 build).
# -Older: an older build's compiled shaders, part F's CONTROL (else the game's). -OutDir: where the test exe is built
# and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\. amd64 at 3840 x 2160 (R-631; the games are
# 32-bit, the shaders the same either way).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock.
# -Reference: the build before Sharp Ray-Traced Reflections (part H: the row off must give its bits; default
# tools\tw\testbin\tw1_1116\older_<game>, built before 40271c78a). -Today: the build before Path-Traced Reflection
# Occlusion (part I: its strength 1 must give its bits; default tools\tw\testbin\tw1_1116\today_<game>).
# Memory (peak private bytes, 12-04): GPU 11.7 GB (Attila's, up at ssr02; + 0.13 GB for B's all-1 stencil):
# RENODX_TW_TEST_MAX_PRIVATE_GB=14, when_ram 15; WARP 12.5 GB (Attila's jumps 10.55 -> 12.52 at the first MSAA pair,
# Thrones' stayed 10.43): the cap 16 (the default), when_ram 16. Never the 8 GB the other GPU tests run under.
param([string]$Game = 'twthronesofbritannia', [string]$GameShaders = '', [string]$Built = '', [string]$Older = '', [string]$OutDir = '',
      [string]$Lock = '', [string]$Reference = '', [string]$Today = '', [switch]$Warp, [switch]$NoLock)
# SSR Quality's, Effects at Output Resolution's, Sharp Ray-Traced Reflections' and the reflections' occlusion floats in b13
# (the game's shared.h).
$settings = if ($Game -eq 'twattila') { @(56, 84, 102, 103) } else { @(41, 67, 92, 93) }
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($GameShaders -eq '') { $GameShaders = "D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_${Game}_pack\cso" }
if ($Built -eq '') { $Built = Join-Path $repairRoot "build32\$Game.include\embed" }
$twTools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Reference -eq '') { $Reference = Join-Path $twTools "testbin\tw1_1116\older_$Game" }
if ($Today -eq '') { $Today = Join-Path $twTools "testbin\tw1_1116\today_$Game" }
$testRoot = Join-Path $repairRoot 'test\tw_thrones_ssr'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) 'tw_thrones_ssr_test_amd64'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:thrones_ssr.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Thrones SSR test compile failed' }
# Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
$arguments = @($GameShaders, $Built, $settings[0], $settings[1], $settings[2], $settings[3])
$arguments += $(if ($Older -ne '') { $Older } else { '-' })
$arguments += @($Reference, $Today)
$lockModule = Join-Path $twTools 'lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_thrones_ssr (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'thrones_ssr.exe') @arguments | Tee-Object -FilePath (Join-Path $testBuild "last_run_$Game.txt")
  if ($LASTEXITCODE -ne 0) { throw 'Thrones SSR test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
