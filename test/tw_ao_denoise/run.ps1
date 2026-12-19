# The ambient occlusion's noise, filter and history in NVIDIA's form (tests.cpp: B1-B3 and the raw pass's wiring) on WARP at
# 3840 x 2160, then the byte list (bytes.py, B6): every add-on shader that reaches a file changed since $ByteBase is
# byte-equal, but for those named in $IntendedShaders (none yet: the new form is off, AO_TEST_ARM, until ao_pass.hpp binds it).
# The arms are built here by arms.py with the add-on build's flags, with the tests' own controls beside them. Everything
# in tools\tw\testbin\tw_ao_denoise (the maintainer's excluded folder). About 2 GB of RAM.
# -Only <test>: one of tile white place filter intel signal settle line motion body raw, no byte list.
param([string]$Only = '')
$ErrorActionPreference = 'Stop'
$ByteBase = '52651d034'
$IntendedShaders = @()
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ao_denoise'
$arms = Join-Path $testBuild 'arms'
$fxc = Join-Path $repairRoot 'bin\fxc.exe'
if (-not (Test-Path -LiteralPath $fxc)) { $fxc = 'D:\Dev\renodx\bin\fxc.exe' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
& python -I -B (Join-Path $PSScriptRoot 'arms.py') --out $arms --fxc $fxc --extra 'shipped:shipped:' --extra 'C-depth:new:AO_FILTER_DEPTH=1e9f' --extra 'C-sigma:new:AO_ARM_CLAMP=1,AO_CLAMP_SIGMAS=1.f,AO_CLAMP_FLOOR=0.f'
if ($LASTEXITCODE -ne 0) { throw 'the arms do not build' }

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot (Join-Path $PSScriptRoot 'tests.cpp') /Fe:ao_denoise.exe /link d3d11.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'AO denoise test compile failed' }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = '1'
try {
  & (Join-Path $testBuild 'ao_denoise.exe') $repairRoot $arms $Only
  $exeExit = $LASTEXITCODE
} finally {
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($exeExit -ne 0) { throw "AO denoise test failed ($exeExit)" }
if ($Only) { return }

$gate = Join-Path $testBuild 'bytes'
& python -I -B (Join-Path $PSScriptRoot 'bytes.py') --base $ByteBase --out $gate --fxc $fxc "--change=$($IntendedShaders -join ',')"
if ($LASTEXITCODE -ne 0) { throw 'the byte list failed' }
& python -I -B (Join-Path $PSScriptRoot 'bytes.py') --base $ByteBase --out "${gate}_control" --fxc $fxc --control
if ($LASTEXITCODE -ne 0) { throw 'the byte list did not see a changed shader' }
'AO DENOISE: B1-B3, the raw pass and the byte list PASS'
