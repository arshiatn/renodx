# The upscalers' shared rules (tests.cpp: the jitter phases, Halton, the colour feed, NVIDIA's preset per mode). CPU only.
# The compile goes through tools\tw's build queue (lab\build_lock.py). The exe in tools\tw\testbin\tw_upscaler_feed\<worktree>.
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
$external = Join-Path $repairRoot 'external'
$testBuild = Join-Path $tools 'testbin\tw_upscaler_feed'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc `
  /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$external\reshade" `
  /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:upscaler_feed.exe `
  /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Upscaler feed test compile failed' }
& (Join-Path $testBuild 'upscaler_feed.exe')
if ($LASTEXITCODE -ne 0) { throw 'Upscaler feed test failed' }
