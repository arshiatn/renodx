# GT-VBGI's scalar Light Bounce against a CPU reference (tests.cpp, R-977): on WARP (CPU) at 3840 x 2160, no GPU lock.
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bounce_reference'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_reference'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$ErrorActionPreference = 'Continue'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:bounce_reference.exe /link d3d11.lib d3dcompiler.lib dxguid.lib dxgi.lib 2>&1 | ForEach-Object { "$_" }
if ($LASTEXITCODE -ne 0) { throw 'Light Bounce reference test compile failed' }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = '1'
try {
  & (Join-Path $testBuild 'bounce_reference.exe') $repairRoot 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw "Light Bounce reference test failed (exit $LASTEXITCODE)" }
} finally {
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
