# Troy's replaced and patched shaders against the game's on the GPU (tests.cpp): the battle fog's Fog Strength (battlefog00..03:
# 018FED0C, its MSAA twin, their shader model 4.1 twins), the campaign vegetation's, the fur's, the campaign trees' and the sails' captures, VFX Brightness's patch.
# -GameShaders: the folder of the game's dumped csos (0x018FED0C, 0xD9A3B04F, 0x4ED4200E, 0x78E00DBB, 0x04C7C807, 0xEE95696C, 0x07321725, 0x5192C0BA, 0x18CE6F5A, 0xF4B04EF3, the particle shaders), only read. -Built: the add-on's
# compiled shaders (build\twtroy.include\embed after a renodx-twtroy.addon64 build). amd64 only (Troy is 64-bit).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock.
param([string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twtroy_pack\cso', [string]$Built = '', [string]$Lock = '',
      [string]$OutDir = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Built -eq '') { $Built = Join-Path $repairRoot 'build\twtroy.include\embed' }
$testRoot = Join-Path $repairRoot 'test\tw_troy_shaders'
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_troy_shaders_test_amd64' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:troy_shaders.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib
if ($LASTEXITCODE -ne 0) { throw 'Troy shader test compile failed' }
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
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_troy_shaders (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
  & (Join-Path $testBuild 'troy_shaders.exe') $GameShaders $Built | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Troy shader test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
