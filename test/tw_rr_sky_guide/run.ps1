# Which form of the sky's colour guide does Ray Reconstruction like best (tests.cpp): NVIDIA's library alone.
# Without -Real: the program is built and its judge tried on made-up pictures, no card.
# -Real <folder>: the shipped nvngx_dlssd.dll's (external\DLSS\lib\Windows_x86_64\rel): all arms on the graphics card, under a shared
# ticket of the maintainer's GPU lock where there is one; at most 240 s, 3 GB, untimed. A sheet of the first cell goes to -Out:
# the truth, gray, RTXPT's, vk_denoise's.
# -Fault deaf (with -Real): the random guide of the control is gray's, must be red. -Layer (with -Real): D3D12's debug layer.
# -Bin: the folder of fxc.exe (the repository's bin). -Out: the program's folder. -BuildOnly: no run; -NoBuild: the program as it is.
param([string]$Real = '', [ValidateSet('', 'deaf')][string]$Fault = '', [switch]$Layer, [string]$Bin = '', [string]$Out = '', [switch]$BuildOnly, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_rr_library.ps1')
$Out = Get-RrFolder 'tw_rr_sky_guide' $Out
if (-not $NoBuild) { Build-RrTest $PSScriptRoot 'rr_sky_guide' $Bin $Out }
if ($BuildOnly) { return }
Invoke-RrTest 'rr_sky_guide' $Out $Real $Fault $Layer 4.5 3
