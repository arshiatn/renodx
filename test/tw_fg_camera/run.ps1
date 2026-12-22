# The camera frame generation gets (tests.cpp): plain C++ on the processor, amd64. Needs the helper's SDKs in build\downloads (as
# its build.ps1). -OutDir: the program's folder.
param([string]$OutDir = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fg_camera'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $root 'src\games\twattila\dlaa_helper'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
# The shaders fg_d3d12.hpp includes, as the helper's build.ps1 makes them.
& "$root\bin\dxc.exe" -nologo -T cs_6_0 -E main -O3 -D MOTION_XY_ROOT -Fh "$OutDir\motion_xy.h" -Vn MOTION_XY "$helper\motion_xy.hlsl"
& "$root\bin\fxc.exe" /nologo /T cs_5_0 /E main /O3 /Fh "$OutDir\motion_xy_11.h" /Vn MOTION_XY_11 "$helper\motion_xy.hlsl"
& "$root\bin\dxc.exe" -nologo -T cs_6_0 -E main -O3 -Fh "$OutDir\fg_ui.h" -Vn FG_UI "$helper\fg_ui.cs_6_0.hlsl"
$nvapi = Join-Path $root 'build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $OutDir
& 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /DWIN32 /D_WINDOWS /DNOMINMAX "/I$root" "-imsvc$root\include" "-imsvc$root\external\reshade" "-imsvc$root\external\DLSS\include" "-imsvc$root\external\Streamline\include" "-imsvc$nvapi" "/I$OutDir" "$PSScriptRoot\tests.cpp" "/Fe:$OutDir\fg_camera.exe" /link /OPT:REF /OPT:ICF "$root\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib" "$nvapi\amd64\nvapi64.lib" d3d11.lib d3d12.lib dxgi.lib shell32.lib version.lib user32.lib advapi32.lib wintrust.lib crypt32.lib dbghelp.lib
if ($LASTEXITCODE -ne 0) { throw 'frame generation camera test: compile failed' }
& "$OutDir\fg_camera.exe"
if ($LASTEXITCODE -ne 0) { throw 'frame generation camera test failed' }
