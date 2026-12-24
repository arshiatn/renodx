# Radiance Cache Depth's row off by default and its bit only with SHaRC (R-1854's add-on half; tests.cpp), on the CPU.
# amd64, no GPU.
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sharc_depth_row'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 `
  /I $repairRoot (Join-Path $PSScriptRoot 'tests.cpp') /Fe:sharc_depth_row.exe
if ($LASTEXITCODE -ne 0) { throw 'SHaRC depth row test compile failed' }
& (Join-Path $testBuild 'sharc_depth_row.exe') $repairRoot | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
if ($LASTEXITCODE -ne 0) { throw 'SHaRC depth row test failed' }
