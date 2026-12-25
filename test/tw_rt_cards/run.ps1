# The flat far soldiers in every ray (tests.cpp: the bars), the helper's own shaders on the card.
# -Step build: the program and take files, through the build queue (-NoQueue: the caller holds a place in it); run: what is built, under a shared
# ticket of the GPU lock (-NoLock: the caller holds it). -Takes: files of take.py. -Rtxdi: RTXDI-Library's root (build\downloads' extracted
# b67f61cd). -Agility: the folder of the Agility SDK's D3D12Core.dll, which the builds with micromaps need. -Out: the program's folder.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Agility = '', [string]$Out = '', [string[]]$Takes = @(),
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoQueue, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Agility -eq '') { $Agility = Join-Path $repairRoot 'build\downloads\agility\1.621.0\extracted\build\native\bin\x64' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_rt_cards') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
$exe = Join-Path $Out 'rt_cards.exe'
if ($Step -ne 'run') {
  if (Test-Path -LiteralPath "$Agility\D3D12Core.dll") {
    New-Item -ItemType Directory -Force -Path (Join-Path $Out 'D3D12') | Out-Null
    Copy-Item -Path "$Agility\*.dll" -Destination (Join-Path $Out 'D3D12') -Force
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $compile = 'C:\Program Files\LLVM\bin\clang-cl.exe', '--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/D_CRT_SECURE_NO_WARNINGS',
             "$PSScriptRoot\tests.cpp", "/Fe:$exe", '/link', 'd3d12.lib', 'dxgi.lib', 'dxguid.lib'
  if (-not $NoQueue) { $compile = @('python', '-I', '-B', (Join-Path $tools 'lab\build_lock.py'), 'run', '--') + $compile }
  & $compile[0] $compile[1..($compile.Count - 1)]
  if ($LASTEXITCODE -ne 0) { throw 'tw_rt_cards did not build' }
}
if ($Step -eq 'build') { return }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "NOTHING RAN: $exe is not built: -Step build with the same -Out"; exit 2 }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_cards (GPU)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2
}
try {
  & $exe $repairRoot $Bin "$Rtxdi\Include" @($Takes -split ',' -ne '')  # powershell -File hands a list over as one word
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit $code
