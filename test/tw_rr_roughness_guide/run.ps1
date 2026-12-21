# Ray Reconstruction's roughness guide of the traced mirrors (tests.cpp; on WARP: no GPU, no window). amd64.
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rr_roughness_guide'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:rr_roughness_guide.exe /link d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'RR roughness guide test compile failed' }
& (Join-Path $testBuild 'rr_roughness_guide.exe') (Join-Path $repairRoot 'src\games\twattila') $PSScriptRoot
if ($LASTEXITCODE -ne 0) { throw 'RR roughness guide test failed' }
