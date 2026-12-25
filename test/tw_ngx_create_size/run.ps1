param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [switch]$Control, [switch]$ModeControl, [ValidateSet('', 'shares', 'display')][string]$Fault = '', [string]$Real = '', [string]$Resize = '', [string]$Helper = '', [switch]$BuildOnly)
# -Control builds with CONTROL_DLSS_LM_CREATE_AT_OPTIMAL (the size choice before X38), -ModeControl with
# CONTROL_NGX_MODE_FIRST_IN_RANGE (Ray Reconstruction's mode before R-2322b M3): the run must FAIL.
# -Fault <name> (R-2995): a planted fault in a mirror of the headers (the worktree is never written), the run must FAIL: Balanced's
# and Performance's shares swapped; the display's size the add-on tells not read.
# -Real <folder>: that folder's nvngx_dlss.dll and nvngx_dlssd.dll answer and create every mode (amd64; the GPU).
# -Resize <folder>: the test runs there (its nvngx_dlss.dll) with the input's size changed every few frames (amd64; the GPU).
# -Helper <folder>: the same through that folder's renodx-tw-dlaa64.exe (helper.cpp; amd64; the GPU).
# -BuildOnly: no run (a build slot is not held while a run waits for the GPU).
$ErrorActionPreference = 'Stop'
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
$includes = @()
if ($Fault -ne '') {
  $mirror = Join-Path $testBuild 'fault_src'
  foreach ($folder in 'games\twattila', 'games\talesofarise_dlss', 'utils', 'mods') {
    & robocopy (Join-Path $repairRoot "src\$folder") (Join-Path $mirror "src\$folder") /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  $planted = @{
    shares = @{ File = 'upscaler_feed.hpp'; Old = '2.f / 3.f, 0.58f, 0.5f, 1.f / 3.f}'; New = '2.f / 3.f, 0.5f, 0.58f, 1.f / 3.f}' }
    display = @{ File = 'dlaa_helper\ngx_mode.hpp'; Old = '(version >= 41 && shared.warm_output_width != 0)'; New = '(false)' }
  }[$Fault]
  $file = Join-Path $mirror "src\games\twattila\$($planted.File)"
  $text = [IO.File]::ReadAllText($file)
  if (([regex]::Matches($text, [regex]::Escape($planted.Old))).Count -ne 1) { throw "${Fault}: its text is not there exactly once" }
  [IO.File]::WriteAllText($file, $text.Replace($planted.Old, $planted.New))
  $includes = @('/I', $mirror)
}
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @defines @includes /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\DLSS\include" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:ngx_create_size.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib version.lib @libraries
if ($LASTEXITCODE -ne 0) { throw 'NGX create size test compile failed' }
if ($Architecture -eq 'amd64') {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\helper.cpp" /Fe:ngx_resize_helper.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'NGX resize helper test compile failed' }
}
if ($BuildOnly) { return }
& (Join-Path $testBuild 'ngx_create_size.exe')
if ($LASTEXITCODE -ne 0) { throw 'NGX create size test failed' }
if ($Real -ne '') {
  & (Join-Path $testBuild 'ngx_create_size.exe') --real (Resolve-Path -LiteralPath $Real).Path
  if ($LASTEXITCODE -ne 0) { throw 'NGX create size test failed on the real runtime' }
}
if ($Resize -ne '') {
  $resizeExe = Join-Path (Resolve-Path -LiteralPath $Resize).Path 'ngx_create_size.exe'
  Copy-Item -LiteralPath (Join-Path $testBuild 'ngx_create_size.exe') -Destination $resizeExe -Force
  & $resizeExe --resize
  if ($LASTEXITCODE -ne 0) { throw 'NGX create size test failed at changing sizes' }
}
if ($Helper -ne '') {
  $helperRoot = (Resolve-Path -LiteralPath $Helper).Path
  Copy-Item -LiteralPath (Join-Path $testBuild 'ngx_resize_helper.exe') -Destination $helperRoot -Force
  Set-Location -LiteralPath $helperRoot
  & (Join-Path $helperRoot 'ngx_resize_helper.exe')
  if ($LASTEXITCODE -ne 0) { throw 'NGX resize test failed through the helper' }
}
