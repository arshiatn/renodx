# The sun and the sky a path of the Light Bounce meets and what a rough reflection takes from the screen (tests.cpp, R-2764 and R-2780): the shipped passes on small scenes of known light;
# every planted fault must be caught. amd64, on the graphics card under a shared ticket of tools/tw's GPU lock.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the test program's folder. NVIDIA's shaders: build\downloads' extracted.
# -Step build (inside build_lock: the program, then its shaders, tw_translate_ahead.ps1), then -Step run, so no build slot waits for the card
# and the card for no compiler; without it both.
param([string]$Bin = '', [string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_path_lights') (Split-Path -Leaf $repairRoot) }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX (Join-Path $PSScriptRoot 'tests.cpp') /Fe:path_lights.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'path lights test compile failed' }
}
$sdks = Join-Path $repairRoot 'build\downloads'
$run = @{ Exe = (Join-Path $Out 'path_lights.exe'); Note = 'every cell'
  Arguments = @($repairRoot, $Bin, "$sdks\rtxdi\extracted\RTXDI-Library-b67f61cd\Include", "$sdks\sharc\extracted\NVIDIA-RTX-SHARC-4e21b585\include",
    "$sdks\rtxpt\extracted\RTXPT-303b408a\Rtxpt\Shaders", $Out) }
if ($Step -ne 'run') {
  . (Join-Path $PSScriptRoot '..\tw_translate_ahead.ps1')
  Invoke-TranslateAhead -Folder $Out -Runs $run
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard $run.Exe $run.Arguments -Minutes 10
if ($LASTEXITCODE -ne 0) { throw 'path lights test failed' }
