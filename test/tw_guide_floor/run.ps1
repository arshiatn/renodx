# Ray Reconstruction's albedo guides in Attila's late pass and in Warhammer III (tests.cpp), on the graphics card; two planted faults in the
# same program. -OutDir: the program's folder. -BuildOnly / -RunOnly: one half.
param([string]$OutDir = '', [switch]$BuildOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_guide_floor\$(Split-Path -Leaf $root)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:guide_floor.exe /link /OPT:REF /OPT:ICF
  if ($LASTEXITCODE -ne 0) { throw 'tw_guide_floor compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $OutDir 'guide_floor.exe') @($root)
if ($LASTEXITCODE -ne 0) { throw 'tw_guide_floor failed' }
