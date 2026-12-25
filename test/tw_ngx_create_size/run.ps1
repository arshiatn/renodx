param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [switch]$Control, [switch]$ModeControl, [string]$Real = '')
# -Control builds with CONTROL_DLSS_LM_CREATE_AT_OPTIMAL (the size choice before X38), -ModeControl with
# CONTROL_NGX_MODE_FIRST_IN_RANGE (Ray Reconstruction's mode before R-2322b M3): the run must FAIL.
# -Real <folder>: that folder's nvngx_dlss.dll and nvngx_dlssd.dll answer and create every mode (amd64; the GPU).
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
trap { if ("$_" -like 'NOT JUDGED*') { Write-Host "$_"; exit 3 }; break }  # neither caught nor missed: the caller judges a -Fault run by its exit code
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ngx_create_size'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $repairRoot "build\tw_ngx_create_size_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$defines = @()
$libraries = @()
if ($Architecture -eq 'amd64') { $libraries = @("$repairRoot\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib", 'd3d12.lib', 'dxgi.lib', 'advapi32.lib', 'shell32.lib') }
if ($Control) { $defines += '/DCONTROL_DLSS_LM_CREATE_AT_OPTIMAL' }
if ($ModeControl) { $defines += '/DCONTROL_NGX_MODE_FIRST_IN_RANGE' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @defines /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\DLSS\include" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:ngx_create_size.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib version.lib @libraries
if ($LASTEXITCODE -ne 0) { throw 'NGX create size test compile failed' }
Invoke-Fault 'the control' { & (Join-Path $testBuild 'ngx_create_size.exe') } -IsFault ($Control -or $ModeControl)
if ($LASTEXITCODE -ne 0) { throw 'NGX create size test failed' }
if ($Real -ne '') {
  & (Join-Path $testBuild 'ngx_create_size.exe') --real (Resolve-Path -LiteralPath $Real).Path
  if ($LASTEXITCODE -ne 0) { throw 'NGX create size test failed on the real runtime' }
}
