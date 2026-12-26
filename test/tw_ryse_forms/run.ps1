# Ryse's Specular Anti-Aliasing and Contact Shadows on the graphics card (tests.cpp): in NVIDIA's and Bend Studio's forms. Needs
# the add-on built. -Include: the folder with its built shader headers (default build\rysesonofrome.include). -OutDir: where the
# exe goes. The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it.
# -NoCompile: run what is built (RENODX_TW_TEST_STEP=build first).
param([string]$Include = '', [string]$OutDir = '', [switch]$NoLock, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $root 'build\rysesonofrome.include' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_forms_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if (-not $NoCompile) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $build
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root /I $Include /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:ryse_forms.exe /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib
  if ($LASTEXITCODE -ne 0) { throw 'Ryse forms test compile failed' }
}
Invoke-OnCard -Exe (Join-Path $build 'ryse_forms.exe') -Arguments @($root) -Minutes 1 -VramGb 2 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse forms test failed' }
