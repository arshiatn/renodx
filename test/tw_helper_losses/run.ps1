# The number of GPU resets that took ray tracing's device, from one helper to the next (tests.cpp). No card. -OutDir: where the program goes.
param([Parameter(Mandatory = $true)][string]$OutDir, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -in 'all', 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & python -I "$PSScriptRoot\lines.py" $root $OutDir
  if ($LASTEXITCODE -ne 0) { throw 'Helper losses: a line of main.cpp or dlaa_bridge.hpp is not there once' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 '-Wno-deprecated-declarations' /I $root /I $OutDir `
    /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:helper_losses.exe /link /OPT:REF /OPT:ICF `
    "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib
  if ($LASTEXITCODE -ne 0) { throw 'Helper losses test compile failed' }
}
if ($Step -in 'all', 'run') {
  & (Join-Path $OutDir 'helper_losses.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Helper losses test failed' }
}
