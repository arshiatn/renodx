# twattila's AO pass, AO filter and reflections (tests.cpp): the game's bindings kept and put back, failures logged, the
# settings' padding, the noise's frame under Ray Reconstruction. On the GPU, amd64. Needs build\twattila.include (a
# renodx-twattila.addon64 build: the embedded shaders; -Include: another build's folder).
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
# -Step build | run | all. -Fault: one place of a header changed (clang's file overlay): the test has to fail in the row named there.
param([string]$Lock = '', [switch]$NoLock, [string]$Include = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [ValidateSet('', 'jitter', 'views')][string]$Fault = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ao_ssr_passes'
$external = Join-Path $repairRoot 'external'
if (-not $Include) { $Include = Join-Path $repairRoot 'build\twattila.include' }
$faults = @{
  # The jitter's change the wrong way round.
  jitter = @{ File = 'anti_aliasing.hpp'; Old = 'now.cameras->previous_jitter[0] - now.cameras->jitter[0]'; New = 'now.cameras->jitter[0] - now.cameras->previous_jitter[0]'; Fails = '1 OWN' }
  views = @{ File = 'anti_aliasing.hpp'; Old = '{motion.redrawn, motion.drawn_motion, motion.drawn_depth}'; New = '{motion.redrawn, motion.drawn_depth, motion.drawn_motion}'; Fails = '1 OWN' }
}
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ao_ssr_passes'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$exe = "ao_ssr_passes$Fault.exe"
$overlay = @()
if ($Fault) {
  $source = Join-Path $repairRoot "src\games\twattila\$($faults[$Fault].File)"
  $text = [IO.File]::ReadAllText($source)
  if (($text.Length - $text.Replace($faults[$Fault].Old, '').Length) -ne $faults[$Fault].Old.Length) { throw "tw_ao_ssr_passes: the fault's place in $source" }
  $changed = Join-Path $testBuild "$Fault.hpp"
  [IO.File]::WriteAllText($changed, $text.Replace($faults[$Fault].Old, $faults[$Fault].New))
  $map = Join-Path $testBuild "$Fault.yaml"
  [IO.File]::WriteAllText($map, (ConvertTo-Json @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false
                                                    roots = @(@{ name = $source; type = 'file'; 'external-contents' = $changed }) } -Depth 5))
  $overlay = @('-Xclang', '-ivfsoverlay', '-Xclang', $map)
}
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @overlay /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" "/Fo$($exe).obj" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'AO and reflection passes test compile failed' }
}
if ($Step -eq 'build') { exit 0 }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ao_ssr_passes (GPU)' -Kind 'shared' -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $lines = @(& (Join-Path $testBuild $exe))
  $code = $LASTEXITCODE
  $lines
  if ($Fault) {
    if ($code -eq 0 -or @($lines -match "FAIL.*$($faults[$Fault].Fails)").Count -eq 0) { throw "tw_ao_ssr_passes: the fault '$Fault' was not seen" }
    "the fault '$Fault' was seen"
  } elseif ($code -ne 0) {
    throw 'AO and reflection passes test failed'
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
exit 0  # a planted fault ended its program with an error, as it must
