# What moves in Ryse, in the rays' scene (tests.cpp, both its cells), on the graphics card through the add-on's own code. Needs the add-on built
# (build\rysesonofrome.include). -GameShaders and -Waves: the folder with the game's dumped vertex shaders and the list of those
# that read the wave constants (tests.cpp E; left out without both). -Tree: another tree whose src is tested (a planted fault), with
# -Base when it has no WavingVertexShader. -OutDir: where the exe goes. The run holds a shared ticket of tools/tw's GPU lock
# (tw_run_on_card.ps1); -NoLock: the caller already holds it.
param([string]$GameShaders = '', [string]$Waves = '', [string]$Tree = '', [switch]$Base, [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Tree -eq '') { $Tree = $root }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_movers_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
$defines = @()
if ($Base) { $defines = @('/DMOVERS_BASE') }
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $root "$root\build\rysesonofrome.include"
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @defines /I $Tree /I $root /I "$root\build\rysesonofrome.include" /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:ryse_movers.exe /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse movers test compile failed' }
$arguments = @()
if ($GameShaders -ne '' -and $Waves -ne '') { $arguments = @($GameShaders, $Waves) }
$failed = @()
foreach ($cell in 'one_buffer', '') {
  Invoke-OnCard -Exe (Join-Path $build 'ryse_movers.exe') -Arguments (@($cell) + $arguments | Where-Object { $_ -ne '' }) -Minutes 1 -VramGb 2 -RamGb 1 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { $failed += $(if ($cell -eq '') { 'a buffer an object' } else { $cell }) }
}
if ($failed.Count -ne 0) { throw "Ryse movers test failed: $($failed -join ', ')" }
