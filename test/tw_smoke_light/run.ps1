# Torch light for smoke, the store of light in space (tests.cpp): the grid, the store against the processor's own sum, a slow and a fast turn,
# no store, the same bytes twice, a reset, the brightness limit, a frame of infinite torches; the smoke's own reader against the light at the very place, beside a wall and over the
# ground; every planted fault must be caught. amd64, on the graphics card (4K, expected about 3 minutes, half of it the processor's sums).
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root. -Out: the test program's folder.
# -Torches: a town's own torches, 8 floats each (place, reach, colour, falloff); '' = 300 of the test's own; 'sun' the sun's share
# alone (part 15), 'paths' the store as the paths' smoke reads it (part 16), 'cards' five cards against the game's own shader (part 17),
# 'fog' the fog before a puff (part 20), 'real' the store with real torches (part 21), 'town' its report without bars: a town with houses.
# -Dumps: the game's shader files (0x<hash>.<target>.cso), for part 17.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card; without it both.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Out = '', [string]$Torches = '', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_smoke_light' }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX (Join-Path $PSScriptRoot 'tests.cpp') /Fe:smoke_light.exe /link d3d11.lib d3d12.lib d3dcompiler.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'smoke light test compile failed' }
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$arguments = @($repairRoot, $Bin, "$Rtxdi\Include", $Out)
if ($Torches -ne '') { $arguments += $Torches }
if ($Torches -eq 'cards') { $arguments += $Dumps }
Invoke-OnCard -Exe (Join-Path $Out 'smoke_light.exe') -Arguments $arguments -Minutes 4 -VramGb 3 -RamGb 2
if ($LASTEXITCODE -ne 0) { throw 'smoke light test failed' }
