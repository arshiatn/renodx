# state.bin by its names (tests.cpp; rt_recording_layout.h), on the CPU: which recordings a later helper plays, which it
# refuses and by what name. amd64, no GPU.
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_recording_layout'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 `
  /I $repairRoot (Join-Path $PSScriptRoot 'tests.cpp') /Fe:recording_layout.exe
if ($LASTEXITCODE -ne 0) { throw 'Recording layout test compile failed' }
& (Join-Path $testBuild 'recording_layout.exe') $repairRoot | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
if ($LASTEXITCODE -ne 0) { throw 'Recording layout test failed' }
