# The sun's lens flares below 100 % render scale, on the graphics card (tests.cpp, its bars): the working tree's vertex shaders against
# the games' own (-Dumps: the folder of dump_shader_<game>_pack\cso, only read), the add-ons' lists and the planted faults.
# -Games: the add-ons to look at (default: all seven); -OutDir: where the exe goes (default build\tw_lens_flares).
# -Step: build (no card) or run (the exe that lies in -OutDir); both by itself.
param([string]$Games = 'twrome2,twwarhammer3,twpharaohdynasties,twtroy,twshogun2completeedition,twwarhammer2,twwarhammer',
      [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [string]$OutDir = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path $root 'build\tw_lens_flares' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root "$PSScriptRoot\tests.cpp" /Fe:lens_flares.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'lens flares test compile failed' }
}
if ($Step -eq 'build') { exit 0 }
Invoke-OnCard (Join-Path $OutDir 'lens_flares.exe') @($root, $Dumps, $Games) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'lens flares test failed' }
exit 0
