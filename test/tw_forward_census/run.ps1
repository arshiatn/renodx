# The Forward Census button's log (tests.cpp): a planted frame, ReShade's command list and queue mocked, on the card
# (a shared ticket of the GPU queue). Needs build\twattila.include (a renodx-twattila.addon64 build: rt_scene.hpp's embedded shaders). -Out: the build
# folder (test programs only in the maintainer's excluded folders).
param([string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_forward_census') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_forward_census'
$external = Join-Path $repairRoot 'external'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
# The compiler's messages into compile.log (its warnings on stderr are no failure; its exit code is).
$ErrorActionPreference = 'Continue'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build\twattila.include" /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" /Fe:forward_census.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
  ForEach-Object { "$_" } | Out-File (Join-Path $Out 'compile.log') -Encoding utf8
$compiled = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($compiled -ne 0) {
  Select-String -LiteralPath (Join-Path $Out 'compile.log') -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
  throw 'forward census test compile failed (compile.log)'
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_forward_census' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  & (Join-Path $Out 'forward_census.exe')
  $code = $LASTEXITCODE
} finally {
  Exit-GpuLock -Record $record
}
if ($code -ne 0) { throw 'forward census test failed' }
