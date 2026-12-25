# The casters of Ryse's Torch and Lamp Shadows through rt_core on the graphics card (tests.cpp). Needs the add-on built
# (build\rysesonofrome.include). Only read: -Packs (every shader of the game's packs). -OutDir: where the exe goes.
# -Step build / run: the one alone.
# The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it.
param([string]$Packs = '', [string]$OutDir = '', [string]$Dxc = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Dxc -eq '') { $Dxc = Join-Path $root 'bin\dxc.exe' }
if ($Packs -eq '') { $Packs = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\shader_packs\ryse\cso' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_torch_casters_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Step -ne 'run') {
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
& python -I (Join-Path $root 'test\tw_object_places\shaders.py') $root $build $Dxc
if ($LASTEXITCODE -ne 0) { throw 'The helper''s shaders failed' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root /I $build /I "$root\build\rysesonofrome.include" /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:ryse_torch_casters.exe /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse torch casters test compile failed' }
}
if ($Step -eq 'build') { return }
Invoke-OnCard -Exe (Join-Path $build 'ryse_torch_casters.exe') -Arguments @($Packs) -Minutes 1 -VramGb 2 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse torch casters test failed' }
