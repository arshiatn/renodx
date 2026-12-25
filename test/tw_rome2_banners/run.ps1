# Rome II's flags and banner poles in the rays' scene from the game's shadow pass, on the card (tests.cpp: bars and controls).
# -Revision: another commit's add-on (67d21b7bc, the one before the rows: it must fail), default the working tree. -Include: the
# include folder of a Rome II build (rt_scene.hpp's embedded shaders, the rows' own). -Dumps: the pack dumps.
# -Fault pole, flag, every_draw, last_view, world, casters or map: that text of the add-on's changed (it must fail).
# -CompileOnly, then -NoCompile: never the card's queue in a build slot.
param([string]$Revision = '', [ValidateSet('', 'pole', 'flag', 'every_draw', 'last_view', 'world', 'casters', 'map')][string]$Fault = '', [string]$Include = '',
  [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
  [string]$BuildDir = (Join-Path "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rome2_banners" (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))), [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
trap { if ("$_" -like 'NOT JUDGED*') { Write-Host "$_"; exit 3 }; break }  # neither caught nor missed: the caller judges a -Fault run by its exit code
$tree = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $tree 'build\twrome2.include' }
$external = Join-Path $tree 'external'
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
Set-Location -LiteralPath $BuildDir
if (-not $NoCompile) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations `
      /I $tree /I (Join-Path $tree 'src\games\twattila') /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" `
      "$PSScriptRoot\tests.cpp" /Fe:rome2_banners.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'The test did not compile' }
}
if ($CompileOnly) { return }
$arm = if ($Revision) { $Revision } else { 'tree' }
$sources = $tree
if ($Revision) {
  $sources = Join-Path $BuildDir "src_$arm"
  New-Item -ItemType Directory -Force -Path $sources | Out-Null
  & git -C $tree archive --format=tar -o "$sources.tar" $Revision src/games/twrome2/addon.cpp
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & "$env:SystemRoot\System32\tar.exe" -xf "$sources.tar" -C $sources
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
}
$planted = @(if ($Fault) { $Fault })
if ($Fault) { $arm = "${arm}_$Fault" }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rome2_banners (GPU)' -Kind shared -NeedVramGb 2 -NeedRamGb 1 -SettleS 0
try {
  Invoke-Fault $arm { & (Join-Path $BuildDir 'rome2_banners.exe') "$sources\src\games\twrome2\addon.cpp" $Dumps @planted } -IsFault ($arm -ne 'tree') | Tee-Object -FilePath (Join-Path $BuildDir "run_$arm.txt")
  if ($LASTEXITCODE -ne 0) { throw "The test failed ($arm)" }
} finally {
  Exit-GpuLock -Record $record
}
