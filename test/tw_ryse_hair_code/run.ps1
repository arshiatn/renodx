# The changes in Ryse's code for its blended hair's motion (tests.cpp), on the processor alone. -Image: the DLSS add-on's debug
# dump Bin64\ryse_image.bin (only read; default: the Steam library's Ryse). -OutDir: where the exe goes (it holds a section of
# the game's size).
param([string]$Image = 'D:\SteamLibrary\steamapps\common\Ryse Son of Rome\Bin64\ryse_image.bin', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_hair_code_test' }
if (-not (Test-Path -LiteralPath $Image)) { throw "No decrypted image at $Image (the DLSS add-on's Advanced debug button saves it)" }
New-Item -ItemType Directory -Force -Path $build | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root /I "$root\external\reshade" "$PSScriptRoot\tests.cpp" /Fe:ryse_hair_code.exe /link /SECTION:.game,ERW user32.lib advapi32.lib shell32.lib version.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse hair code test compile failed' }
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return 'built: ryse_hair_code' }
& (Join-Path $build 'ryse_hair_code.exe') $Image
if ($LASTEXITCODE -ne 0) { throw 'Ryse hair code test failed' }
