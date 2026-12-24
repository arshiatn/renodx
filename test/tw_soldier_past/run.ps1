# The soldiers' last frame on the GPU (tests.cpp): the bars, soldiers never seen before (-Part cold), ways longer than
# the men stand apart (-Part long), or the price (-Part price; -Quiet: alone on
# the card, for numbers to keep). About 1 to 2 minutes a part.
# Needs the recorded scenes (not in the repository): -Data, the folder with scene.bin and code2\places_*.bin.
# The exe goes to -OutDir, by default tools\tw\testbin\tw_soldier_past\<worktree> (the maintainer's excluded folder). The GPU run holds a ticket of
# tools/tw's GPU lock: shared (2 GB of video memory, 1.5 of RAM), with -Quiet an exclusive one. -Step build: the exe alone
# (through the build queue), run: what is built. RENODX_TW_TEST_DEBUG=1: with D3D11's debug layer.
param([ValidateSet('bars', 'cold', 'long', 'price')][string]$Part = 'bars', [switch]$Quiet, [int]$Rounds = 20, [switch]$NoLock,
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [string]$OutDir = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_soldier_past') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))),
      [string]$Data = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\night_1221\r2397'))
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot "$PSScriptRoot\tests.cpp" /Fe:soldier_past.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib d3dcompiler.lib psapi.lib
  if ($LASTEXITCODE -ne 0) { throw 'soldier past test compile failed' }
}
if ($Step -eq 'build') { return }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = if ($Quiet) { Enter-GpuLock -Script $PSCommandPath -Note 'tw_soldier_past price (GPU, alone)' -Kind exclusive }
            else { Enter-GpuLock -Script $PSCommandPath -Note 'tw_soldier_past (GPU)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 1.5 }
}
try {
  $places = (Get-ChildItem (Join-Path $Data 'code2\places_*.bin') | ForEach-Object { $_.FullName }) -join ','
  & (Join-Path $OutDir 'soldier_past.exe') (Join-Path $repairRoot 'src\games\twattila') (Join-Path $Data 'scene.bin') $places $(if ($Quiet) { 'price' } else { $Part }) $Rounds
  $exit = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($exit -ne 0) { throw "soldier past test failed ($Part, exit $exit)" }
"SOLDIER PAST ($Part): every row PASS"
