# Pharaoh's shadow-map table and ray-traced captures against the game's own bytes (tests.cpp): Three Shadow Cascades Under Rays
# over Pharaoh.exe's shadow setup and Dead Unit Detail's pattern over its soldier update (read from the Steam folder, or -Exe),
# and on the GPU (tw_test::Adapter) the captures against the game's vertex shaders (stream output: no screen-sized parts) and VFX,
# Fire Brightness and Fog Strength on the game's pixel shaders.
# -GameShaders: the folder of the game's dumped csos (0x16D14106, 0x81696642, 0x655AB38D, 0xE7792B60, 0x621E86DD, 0xF81881EB, 0x1ACBD907, those of parts 12-16; not in the
# repository), only read.
# -Built: the add-on's compiled shaders (build\twpharaohdynasties.include\embed after a renodx-twpharaohdynasties.addon64
# build). -OutDir: where the test exe is built and run (default build\tw_pharaoh_test_<arch>; ATN's antivirus-excluded test
# folder, tools\tw\testbin, when given). Run as amd64 (the game's) and x86.
# -TroySources, -TroyBuilt: Troy's sources (src\games\twtroy) and compiled shaders, for Troy's shaders of parts 14 and 17 (default: this
# tree's and its build's; part 17 not run without that build).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket). -BuildOnly: the exe alone.
# -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twpharaohdynasties_pack\cso', [string]$Built = '',
      [string]$Exe = 'C:\Program Files (x86)\Steam\steamapps\common\Total War PHARAOH DYNASTIES\Pharaoh.exe', [string]$OutDir = '',
      [string]$TroySources = '', [string]$TroyBuilt = '',
      [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Built -eq '') { $Built = Join-Path $repairRoot 'build\twpharaohdynasties.include\embed' }
if ($TroySources -eq '') { $TroySources = Join-Path $repairRoot 'src\games\twtroy' }
if ($TroyBuilt -eq '') { $TroyBuilt = Join-Path $repairRoot 'build\twtroy.include\embed' }
$testRoot = Join-Path $repairRoot 'test\tw_pharaoh'
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $repairRoot "build\tw_pharaoh_test_$Architecture" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I (Split-Path $Built) /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:pharaoh.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib "$repairRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib
if ($LASTEXITCODE -ne 0) { throw 'Pharaoh test compile failed' }
if ($BuildOnly) { return }
$list = @()
if (Test-Path -LiteralPath $TroyBuilt) {
  & python -I (Join-Path $testRoot 'made_shaders.py') (Join-Path $testBuild 'made_shaders.tsv') $GameShaders $Built $TroySources $TroyBuilt
  if ($LASTEXITCODE -ne 0) { throw 'made_shaders.py failed' }
  $list = @($TroyBuilt, (Join-Path $testBuild 'made_shaders.tsv'))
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
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_pharaoh $Architecture (GPU)" -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
  & (Join-Path $testBuild 'pharaoh.exe') $GameShaders $Built $Exe @list | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Pharaoh test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
