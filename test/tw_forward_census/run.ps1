# The Forward Census button (tests.cpp): a planted frame's log against golden.txt, byte for byte; each planted field
# changed alone must give another log. WARP (states and occlusion queries only: no GPU lock). Needs build\twattila.include
# (a renodx-twattila.addon64 build: the add-on's embedded shaders). -Out: the build folder (test programs only in the
# maintainer's excluded folders). -Write: golden.txt written anew from the run (read it before you commit it).
param([string]$Out = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_forward_census'), [switch]$Write)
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
& (Join-Path $Out 'forward_census.exe') (Join-Path $testRoot 'golden.txt') $(if ($Write) { 'write' })
if ($LASTEXITCODE -ne 0) { throw 'forward census test failed' }
