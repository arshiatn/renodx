# Warhammer III's hills out of the view against the game's own hull shader (tests.cpp), with its planted fault. amd64 only.
# -GameShaders: the folder with the game's 0xF253B1D0.hs_5_0.cso, only read.
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# -Step build | card: one part alone (build: the build queue's; card: a small shared ticket of tools/tw's GPU lock).
# -Tools: the folder of clang-cl.exe (default: LLVM's).
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso', [string]$Tools = '', [ValidateSet('all', 'build', 'card')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$testRoot = $PSScriptRoot
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$clang = if ($Tools) { Join-Path $Tools 'clang-cl.exe' } else { 'C:\Program Files\LLVM\bin\clang-cl.exe' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -in 'all', 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & $clang --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:warhammer3_hills.exe /Fo:warhammer3_hills.obj /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Warhammer III hills test compile failed' }
}
if ($Step -in 'all', 'card') {
  . (Join-Path $repairRoot 'test\tw_run_on_card.ps1')
  Invoke-OnCard -Exe (Join-Path $OutDir 'warhammer3_hills.exe') -Arguments $GameShaders, $repairRoot -Minutes 1 -VramGb 1 -RamGb 1
  if ($LASTEXITCODE -ne 0) { throw 'Warhammer III hills test failed' }
  'All passed.'
}
