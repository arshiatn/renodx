# Radiance Cache Depth 3 off = today's SHaRC update (R-1854; tests.cpp), on the CPU. amd64, no GPU.
# -Base / -New: two helper build folders (build.ps1's output: rt_sharc_update.h, rt_sharc_update_regir.h) whose headers
# must be byte-identical; without them only the source rules run.
param([string]$Base = '', [string]$New = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sharc_depth'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 `
  /I $repairRoot (Join-Path $PSScriptRoot 'tests.cpp') /Fe:sharc_depth.exe
if ($LASTEXITCODE -ne 0) { throw 'SHaRC depth test compile failed' }
$arguments = @($repairRoot)
if ($Base -ne '' -and $New -ne '') { $arguments += @($Base, $New) }
& (Join-Path $testBuild 'sharc_depth.exe') @arguments | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
if ($LASTEXITCODE -ne 0) { throw 'SHaRC depth test failed' }
