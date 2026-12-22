# The rays' captures that needed a new path in rt_core (tests.cpp): the sprite soldiers' imposter vertex shader of Warhammer
# (sm 4.0 and 4.1), Troy, Warhammer II and Pharaoh streamed out through its game's gs_main and through
# twattila/rt_capture_imposter_gs.h (the bytes the add-ons embed), and Warhammer's, Warhammer II's, Warhammer III's and Rome
# II's tessellated rigid objects and Rome II's tessellated terrain through their add-on's capture and rows shaders, and
# Attila's batched unit capture against its streamed one (and its 4-bone units under the 64-bit port's IA slot 15), on the GPU.
# amd64 (the games are 64-bit; the device runs Rome II's and Attila's 32-bit add-on's shaders the same).
# -GameShaders: the folder holding dump_shader_<game>_pack\cso (default the decompiler's, only read). -Built: the folder holding
# <game>.include\embed (default this tree's build, after renodx-twwarhammer.addon64, renodx-twwarhammer2.addon64 and
# renodx-twwarhammer3.addon64); -Built32 the same for the 32-bit games (default this tree's build32, after
# renodx-twrome2.addon32 and renodx-twattila.addon32). -OutDir:
# where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock. -Cuts: a ';' list of
# .cso folders for part L's shaders no dump holds (blood.pack: the pack cuts). -Parts: RAYS_CAPTURES_PARTS (tests.cpp).
# -Step build: the exe alone (the build queue's part: build_lock.py run -- ... -Step build); -Step run: the exe -Step
# build made, run alone; default both.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [string]$Built = '',
      [string]$Built32 = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [string]$Cuts = '', [string]$Parts = '',
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Built -eq '') { $Built = Join-Path $repairRoot 'build' }
if ($Built32 -eq '') { $Built32 = Join-Path $repairRoot 'build32' }
$testRoot = Join-Path $repairRoot 'test\tw_rays_captures'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:rays_captures.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Rays captures test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$callerParts = $env:RAYS_CAPTURES_PARTS
if ($Parts) { $env:RAYS_CAPTURES_PARTS = $Parts }
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rays_captures (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # -File drops an empty argument: the cut folders only when given.
  $cutArgs = @()
  if ($Cuts) { $cutArgs = @($Cuts) }
  & (Join-Path $OutDir 'rays_captures.exe') $GameShaders $Built $Built32 $repairRoot @cutArgs | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  if ($LASTEXITCODE -eq 2) { exit 2 }  # nothing ran: the program said why
  if ($LASTEXITCODE -ne 0) { throw 'Rays captures test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
  $env:RAYS_CAPTURES_PARTS = $callerParts
}
