# R-2514 P (tests.cpp): the places, sums, budget and growth of the ray tracing clusters (dlaa_helper/rt_cluster_places.hpp) in a
# state machine of a request's writes, waits and reads: the good code without a fault, each planted fault caught by its own
# rule, a full card, 2,000 random requests. No graphics card, no game build, seconds.
# -Log: the same rules on a helper's step log of one request (RENODX_TW_TEST_CLAS_PLACES=check or steps); -Spoil: also on it made wrong.
# -Out: the build folder (test programs only in the maintainer's excluded folder).
param([string]$Log = '', [switch]$Spoil, [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_cluster_places'
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_cluster_places') (Split-Path -Leaf $repoRoot) }
if ($Log -ne '') { $Log = (Resolve-Path -LiteralPath $Log).Path }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Out
& 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /W4 -Wno-missing-designated-field-initializers "/I$repoRoot" "$testRoot\tests.cpp" /Fe:cluster_places.exe
if ($LASTEXITCODE -ne 0) { throw 'Cluster places test compile failed' }
$arguments = @()
if ($Log -ne '') { $arguments += $Log }
if ($Spoil) { $arguments += '--spoil' }
& (Join-Path $Out 'cluster_places.exe') @arguments
if ($LASTEXITCODE -ne 0) { throw 'Cluster places test failed' }
