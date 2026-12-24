# The resident's moments planes (tests.cpp; rt_serve.h MomentsFile, resident protocol v1.3 `planes`), on the CPU.
# amd64, no GPU.
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_resident_moments'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repoRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN `
  /I $repoRoot /imsvc (Join-Path $repoRoot 'external\json\single_include') (Join-Path $PSScriptRoot 'tests.cpp') bcrypt.lib /Fe:resident_moments.exe
if ($LASTEXITCODE -ne 0) { throw 'Resident moments test compile failed' }
& (Join-Path $testBuild 'resident_moments.exe') | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
if ($LASTEXITCODE -ne 0) { throw 'Resident moments test failed' }
