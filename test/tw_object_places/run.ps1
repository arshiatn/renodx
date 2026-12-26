# The list of a game's things by their matrix (tests.cpp), on the graphics card through rt_core.hpp's own capture and trace and the
# helper's own shaders. Needs one add-on's compiled shader headers (-Shaders: a clip-space game's, build\rysesonofrome.include).
# -OutDir: where the programs go. -Step build / run: the one alone; build makes a second program with the planted faults (faults.py).
# -Step streams_build / streams: B16's draws of Total War (streams.cpp) alone, before and after; both and build and run have them, too.
# -Step places: the run without them.
# -Step room: B27 and S27 alone (R-3017), over the rt_core.hpp before them, where both must fail, and now.
# -Bars: some of the bars. The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller holds it.
param([string]$Shaders = '', [string]$OutDir = '', [ValidateSet('both', 'build', 'run', 'faults', 'streams_build', 'streams', 'places', 'room')][string]$Step = 'both', [string[]]$Bars = @(), [string]$Dxc = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Shaders -eq '') { $Shaders = Join-Path $root 'build\rysesonofrome.include' }
if ($Dxc -eq '') { $Dxc = Join-Path $root 'bin\dxc.exe' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_object_places_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Step -in 'both', 'build', 'streams_build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $build
  & python -I "$PSScriptRoot\shaders.py" $root $build $Dxc
  if ($LASTEXITCODE -ne 0) { throw 'Object places shaders failed' }
  & python -I "$PSScriptRoot\faults.py" $root $build
  if ($LASTEXITCODE -ne 0) { throw 'Object places faults: a text is not there once' }
  $common = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations', '/I', $root, '/I', $build, '/I', $Shaders,
              '/I', "$root\external\reshade", '/I', "$root\external\frozen\include", '/I', "$root\external\Detours\include", '/I', "$root\external\gtl\include")
  $libraries = @('/link', '/OPT:REF', '/OPT:ICF', "$root\external\Detours\lib.X64\detours.lib", 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib', 'shell32.lib',
                 'ole32.lib', 'version.lib')
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common "$PSScriptRoot\streams.cpp" /Foobject_streams.obj /Fe:object_streams.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Object streams test compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /DSTREAMS_BASE -Xclang -ivfsoverlay -Xclang "$build\base.yaml" "$PSScriptRoot\streams.cpp" /Foobject_streams_base.obj /Fe:object_streams_base.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Object streams test over the rt_core.hpp before: compile failed' }
}
if ($Step -in 'both', 'build') {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common "$PSScriptRoot\tests.cpp" /Foobject_places.obj /Fe:object_places.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Object places test compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /DPLANTED -Xclang -ivfsoverlay -Xclang "$build\overlay.yaml" "$PSScriptRoot\tests.cpp" /Foobject_places_faults.obj /Fe:object_places_faults.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Object places test with the planted faults: compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /DPLANTED -Xclang -ivfsoverlay -Xclang "$build\overlay.yaml" "$PSScriptRoot\streams.cpp" /Foobject_streams_faults.obj /Fe:object_streams_faults.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Object streams test with the planted faults: compile failed' }
  foreach ($name in @('tests', 'places'), @('streams', 'streams')) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /DSTREAMS_PARENT -Xclang -ivfsoverlay -Xclang "$build\parent.yaml" "$PSScriptRoot\$($name[0]).cpp" "/Foobject_$($name[1])_parent.obj" "/Fe:object_$($name[1])_parent.exe" @libraries
    if ($LASTEXITCODE -ne 0) { throw "Object $($name[1]) test over the rt_core.hpp before R-3017: compile failed" }
  }
}
if ($Step -in 'both', 'run', 'streams') {
  Invoke-OnCard -Exe (Join-Path $build 'object_streams_base.exe') -Arguments 'streams_base.log' -Minutes 4 -VramGb 2 -RamGb 3 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'Object streams before: failed' }
  Invoke-OnCard -Exe (Join-Path $build 'object_streams.exe') -Arguments 'streams.log', 'streams_base.log' -Minutes 4 -VramGb 2 -RamGb 3 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'Object streams test failed' }
}
if ($Step -in 'both', 'run', 'places') {
  Invoke-OnCard -Exe (Join-Path $build 'object_places.exe') -Arguments $Bars -Minutes 6 -VramGb 2 -RamGb 3 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'Object places test failed' }
}
if ($Step -in 'both', 'run', 'room') {
  foreach ($one in @('object_places_parent.exe', @('B27'), 1), @('object_streams_parent.exe', @('rooms'), 1), @('object_places.exe', @('B27'), 0), @('object_streams.exe', @('rooms'), 0)) {
    Invoke-OnCard -Exe (Join-Path $build $one[0]) -Arguments $one[1] -Minutes 6 -VramGb 2 -RamGb 3 -NoLock:$NoLock
    if ($LASTEXITCODE -ne $one[2]) { throw "No room: $($one[0]) ended with $LASTEXITCODE, wanted $($one[2])" }
  }
  $global:LASTEXITCODE = 0
}
if ($Step -in 'both', 'faults') {
  $unseen = 0
  $lines = @('0 all nothing planted') + @(& python -I "$PSScriptRoot\faults.py" --list)
  foreach ($line in $lines) {
    $number, $bar, $what = $line -split ' ', 3
    # Nothing planted: every bar, so that none is red without its fault.
    $arguments = @('fault', $number) + $(if ($bar -ne 'all') { @($bar) } else { @() })
    $exe = 'object_places_faults.exe'
    if ($bar -eq 'S27') {
      $exe = 'object_streams_faults.exe'
      $arguments = @('rooms', 'fault', $number)
    }
    $said = @(Invoke-OnCard -Exe (Join-Path $build $exe) -Arguments $arguments -Minutes 6 -VramGb 2 -RamGb 3 -NoLock:$NoLock)
    $caught = $LASTEXITCODE -eq 1 -and @($said -match "^$bar\s+FAIL").Count -ne 0
    $good = if ($number -eq '0') { $LASTEXITCODE -eq 0 } else { $caught }
    # 104 is the driver's own fault, told only: a later driver may have it no more.
    if (-not $good -and $number -ne '104') { $unseen += 1; $said }
    "FAULT $number ($bar, $what): $(if ($number -eq '0') { if ($good) { 'PASS' } else { 'FAIL' } } elseif ($good) { 'caught' } else { 'NOT CAUGHT' })"
  }
  $global:LASTEXITCODE = 0
  if ($unseen -ne 0) { throw "Object places: $unseen planted faults not caught" }
}
