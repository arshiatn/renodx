# The far trees' cards in the sun's shadow maps against the shipped vertex shaders, on the graphics card (tests.cpp: the bars). No add-on build needed.
# -Dumps / -DumpsTdd: the folders with the game's and The Dawnless Days' shipped shaders (not in the repository). -Step build: the program
# alone (the build queue); run: the program made before. -OutDir: where it goes. -NoLock: the caller holds the GPU lock.
param([string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$DumpsTdd = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\twattila_tdd\cso'),
      [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_far_tree_cards') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:far_tree_cards.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_far_tree_cards did not compile' }
}
if ($Step -ne 'build') {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  Invoke-OnCard (Join-Path $OutDir 'far_tree_cards.exe') @((Join-Path $repoRoot 'src\games\twattila\shaders'), $Dumps, $DumpsTdd) -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'tw_far_tree_cards failed' }
}
