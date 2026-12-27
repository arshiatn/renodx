# Makes the tree's one precompiled part (test\tw_precompiled.ps1, Get-TreePart) before the first test that asks for it: a build step of its own, for a list of
# tests that starts several at once. It takes 3.4 GB, a program over the part 1.0 to 2.5; without this step the first test that asks makes it. Nothing to do: .3 s.
# -Include: the tree's twattila build folder, the same as the tests say.
param([string]$Include = '', [ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
if ($Include -eq '') { $Include = Join-Path $PSScriptRoot "..\..\$(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })\twattila.include" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation | Out-Null
Get-TreePart $Include $Architecture
