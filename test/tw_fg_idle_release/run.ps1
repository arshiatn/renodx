# DLSS Frame Generation off for long gives its video memory back (tests.cpp): the real helper of -Helper (a folder with
# renodx-tw-dlaa64.exe, Streamline's and NVIDIA's DLLs) on a desktop of its own, under a shared ticket of tools/tw's GPU lock.
# -BuildOnly: compiled only, into -Build; -RunOnly: that program, not compiled again. -Part: one of its three parts alone.
param([string]$Helper = '', [Parameter(Mandatory)][string]$Build, [switch]$BuildOnly, [switch]$RunOnly, [ValidateSet('', 'idle', 'switch', 'refused')][string]$Part = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $RunOnly) {
  New-Item -ItemType Directory -Force -Path $Build | Out-Null
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $Build
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fo:fg_idle_release.obj /Fe:fg_idle_release.exe /link user32.lib gdi32.lib d3d11.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'FG idle release test compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$folder = (Resolve-Path -LiteralPath $Helper).Path
# build.ps1 does not put these beside the helper: named here, before the wait for a ticket ends in NOT RUN.
$missing = @('nvngx_dlss.dll', 'nvngx_dlssg.dll', 'sl.interposer.dll', 'sl.common.dll', 'sl.dlss_g.dll', 'sl.reflex.dll', 'sl.pcl.dll' | Where-Object { -not (Test-Path -LiteralPath (Join-Path $folder $_)) })
if ($missing.Count -ne 0) { throw "FG idle release test not run, $folder has no $($missing -join ', ')" }
Copy-Item -LiteralPath (Join-Path $Build 'fg_idle_release.exe') -Destination $folder -Force
Invoke-OnCard (Join-Path $folder 'fg_idle_release.exe') -Arguments @($Part | Where-Object { $_ }) -Minutes 28 -VramGb 5 -RamGb 3 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "FG idle release test: exit $LASTEXITCODE (1 failed, 2 not run)" }
