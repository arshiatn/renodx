# The Forward Census button's log (tests.cpp): a planted frame, ReShade's command list and queue mocked, on the card
# (a shared ticket of the GPU queue). Needs build\twattila.include (a renodx-twattila.addon64 build: rt_scene.hpp's embedded shaders). -Out: the build
# folder (test programs only in the maintainer's excluded folders). -Step build | run: one half alone.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_forward_census') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_forward_census'
$external = Join-Path $repairRoot 'external'
$programs = @('forward_census', 'forward_census_target_index')
$frame = '1. the planted frame'  # tests.cpp's line before it
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  # The planted fault: the add-on's own targets asked for by their index, not their slot (it read far outside the views' list).
  $shadow = Join-Path $Out 'target_index\src\games\twattila'
  New-Item -ItemType Directory -Force -Path $shadow | Out-Null
  $header = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\forward_census.hpp'))
  $right = 'static_cast<uint32_t>(slot))'
  if (([regex]::Matches($header, [regex]::Escape($right))).Count -ne 1) { throw "forward_census.hpp has no single '$right'" }
  [IO.File]::WriteAllText((Join-Path $shadow 'forward_census.hpp'), $header.Replace($right, 'static_cast<uint32_t>(slot - dxbc::MOTION_TARGET))'))
  foreach ($program in $programs) {
    $first = $(if ($program -eq $programs[0]) { @() } else { @('/I', (Join-Path $Out 'target_index'), '/I', (Join-Path $repairRoot 'src\games\twattila')) })
    # The compiler's messages into <program>.log (its warnings on stderr are no failure; its exit code is).
    $ErrorActionPreference = 'Continue'
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @first /I $repairRoot /I "$repairRoot\build\twattila.include" /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" "/Fe:$program.exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
      ForEach-Object { "$_" } | Out-File (Join-Path $Out "$program.log") -Encoding utf8
    $compiled = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($compiled -ne 0) {
      Select-String -LiteralPath (Join-Path $Out "$program.log") -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
      throw "forward census test compile failed ($program.log)"
    }
  }
}
if ($Step -eq 'build') { return }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_forward_census' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  & (Join-Path $Out "$($programs[0]).exe")
  $code = $LASTEXITCODE
  # The planted fault reads outside the list: an access violation in the planted frame is its own end.
  $said = @(Invoke-Fault $programs[1] { & (Join-Path $Out "$($programs[1]).exe") } -OtherVerdict { param($code, $lines) $code -eq -1073741819 -and $lines[-1] -eq $frame })
  $fault = $LASTEXITCODE
} finally {
  Exit-GpuLock -Record $record
}
if ($code -ne 0) { throw 'forward census test failed' }
if ($fault -eq 0 -or $said -notcontains $frame) { throw 'CONTROL: the targets asked for by their index passed' }
"FORWARD CENSUS: PASS; the planted fault is caught (exit $fault)"
