# Skin in Ray Reconstruction's guides and the Light Bounce's prepare of Rome II and Thrones of Britannia (tests.cpp), on the graphics card, the
# planted faults in the same program. -OutDir: the program's folder. -Dumps: the folder of the games' shader dumps. -BuildOnly / -RunOnly: one half.
param([string]$OutDir = '', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [switch]$BuildOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_skin_stencil\$(Split-Path -Leaf $root)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:skin_stencil.exe /link /OPT:REF /OPT:ICF
  if ($LASTEXITCODE -ne 0) { throw 'tw_skin_stencil compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $OutDir 'skin_stencil.exe') @($root, $Dumps)
if ($LASTEXITCODE -ne 0) { throw 'tw_skin_stencil failed' }
