# Does Ray Reconstruction obey the Disocclusion Mask, and is there a ghost to remove (tests.cpp): NVIDIA's library alone.
# Without -Real: the program is built and its judge tried on made-up pictures, no card.
# -Real <folder>: the shipped nvngx_dlssd.dll's (external\DLSS\lib\Windows_x86_64\rel): all arms on the graphics card, under a shared
# ticket of the maintainer's GPU lock where there is one; at most 300 s, 5 GB, untimed. Pictures of six squares go to -Out.
# -Fault (with -Real), each must be red: shift, the marks 480 pixels to the right; motion, its sign turned in every arm;
# planted, no old picture in the arm that must show one; forgetful, the reset flag one frame behind the change in the arms that must remember.
# -Cell asleep: does the library fall asleep in a still picture; -Cell inputs: does it read what only Streamline's header explains (cells.hpp).
# Their faults: slow, unwired.
# -Layer (with -Real): four frames with D3D12's debug layer alone.
# -Bin: the folder of fxc.exe (the repository's bin). -Out: the program's folder. -BuildOnly: no run; -NoBuild: the program as it is.
param([string]$Real = '', [ValidateSet('', 'shift', 'motion', 'planted', 'forgetful', 'slow', 'unwired')][string]$Fault = '', [ValidateSet('run', 'asleep', 'inputs')][string]$Cell = 'run', [switch]$Layer, [string]$Bin = '', [string]$Out = '', [switch]$BuildOnly, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_rr_library.ps1')
$Out = Get-RrFolder 'tw_rr_forget' $Out
if (-not $NoBuild) {
  if ($Bin -eq '') { $Bin = Join-Path $rrRoot 'bin' }
  & (Join-Path $Bin 'fxc.exe') /nologo /T cs_5_0 /E main /O3 /WX /Fh (Join-Path $Out 'cells.h') /Vn RR_CELLS (Join-Path $PSScriptRoot 'cells.hlsl') | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'cells.hlsl compile failed' }
  Build-RrTest $PSScriptRoot 'rr_forget' $Bin $Out
}
if ($BuildOnly) { return }
Invoke-RrTest 'rr_forget' $Out $Real $Fault $Layer 5.5 5 $Cell
