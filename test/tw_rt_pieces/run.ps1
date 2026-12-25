# The shared pieces of the soldiers' corners (tests.cpp): their places, their list, when a buffer is written again or released, each planted
# fault found by its rule. No graphics card, no game build, seconds.
# -Out: the build folder (test programs only in the maintainer's excluded folder).
param([string]$Out = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_pieces') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Out
& 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++latest /EHsc /O2 /MT /W4 /DNOMINMAX -Wno-missing-designated-field-initializers "/I$repoRoot" "$PSScriptRoot\tests.cpp" /Fe:rt_pieces.exe
if ($LASTEXITCODE -ne 0) { throw 'Shared pieces test compile failed' }
& (Join-Path $Out 'rt_pieces.exe')
if ($LASTEXITCODE -ne 0) { throw 'Shared pieces test failed' }
