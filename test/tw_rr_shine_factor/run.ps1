# Does RTX Remix' roughness factor on the shine guide bring detail back behind Ray Reconstruction (tests.cpp): NVIDIA's library alone.
# Without -Real: the program is built and its judge tried on made-up numbers, no card.
# -Real <folder>: the shipped nvngx_dlssd.dll's (external\DLSS\lib\Windows_x86_64\rel): all arms on the graphics card, under a shared
# ticket of the maintainer's GPU lock where there is one; at most 420 s, 4 GB, untimed. Pictures of five squares go to -Out.
# -Fault (with -Real), each must be red: alpha, the factor of alpha in place of the roughness; jitter, motion: their signs turned in every arm;
# guide: the arm without the inlay's pattern in its shine guide keeps it. -Layer (with -Real): four frames with D3D12's debug layer alone.
# -Bin: the folder of fxc.exe (the repository's bin). -Out: the program's folder. -BuildOnly: no run; -NoBuild: the program as it is.
param([string]$Real = '', [ValidateSet('', 'alpha', 'jitter', 'motion', 'guide')][string]$Fault = '', [switch]$Layer, [string]$Bin = '', [string]$Out = '', [switch]$BuildOnly, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_rr_library.ps1')
$Out = Get-RrFolder 'tw_rr_shine_factor' $Out
if (-not $NoBuild) { Build-RrTest $PSScriptRoot 'rr_shine_factor' $Bin $Out }
if ($BuildOnly) { return }
Invoke-RrTest 'rr_shine_factor' $Out $Real $Fault $Layer 7.5 4
