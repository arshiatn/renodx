# vMF diffuse S1 (tests.cpp): src/games/twattila/vmf_diffuse.hlsli against its CPU twin, S0's walk and model, on the GPU
# with fxc (cs_5_0, D3D11) and dxc (cs_6_5, D3D12). amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself). -Cpu: the CPU gates only (tests.exe --cpu), no lock.
# Every run first builds and runs the median pin's control (d_vmf_s2s6_1207.md H-S2, CPU): tests.cpp against a copy of
# vmf_diffuse.h with VMF_MEDIAN_RHO + 0.001; its pin gate must fail.
param([string]$Bin = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$Cpu)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_vmf_diffuse'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if (-not (Test-Path -LiteralPath (Join-Path $Bin 'dxcompiler.dll'))) { throw "no dxcompiler.dll in $Bin (pass -Bin)" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_vmf_diffuse'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:vmf_diffuse.exe /link d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'vMF diffuse test compile failed' }
$header = Join-Path $repairRoot 'src\games\twattila\vmf_diffuse.h'
$controlFolder = Join-Path $testBuild 'pin_control'
New-Item -ItemType Directory -Force -Path $controlFolder | Out-Null
$controlHeader = Join-Path $controlFolder 'vmf_diffuse.h'
$pinPattern = 'VMF_MEDIAN_RHO = ([0-9.]+)f;'
$headerText = [IO.File]::ReadAllText($header)
$pinMatch = [regex]::Match($headerText, $pinPattern)
if (-not $pinMatch.Success) { throw "no '$pinPattern' in $header" }
$movedValue = ([double]$pinMatch.Groups[1].Value + 0.001).ToString('0.0######', [Globalization.CultureInfo]::InvariantCulture)
[IO.File]::WriteAllText($controlHeader, $headerText.Replace($pinMatch.Value, "VMF_MEDIAN_RHO = ${movedValue}f;"))
"pin control: VMF_MEDIAN_RHO $($pinMatch.Groups[1].Value) -> $movedValue; sha256 $((Get-FileHash -LiteralPath $header).Hash.Substring(0, 16)) (header) / $((Get-FileHash -LiteralPath $controlHeader).Hash.Substring(0, 16)) (copy)"
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DVMF_PIN_CONTROL "/I$controlFolder" "$testRoot\tests.cpp" /Fe:vmf_diffuse_pin_control.exe /link d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'vMF diffuse pin control compile failed' }
$controlLines = & (Join-Path $testBuild 'vmf_diffuse_pin_control.exe') $repairRoot $Bin --cpu
$controlExit = $LASTEXITCODE
$controlPin = @($controlLines | Where-Object { $_ -like '* VMF_MEDIAN_RHO pin*' })
$controlPin
if ($controlExit -eq 0 -or $controlPin.Count -ne 1 -or -not $controlPin[0].StartsWith('FAIL ')) {
  throw 'CONTROL PASSES (wrong): the pin gate did not fail on the moved constant'
}
'CONTROL fails as required: the pin gate on VMF_MEDIAN_RHO + 0.001'
if ($Cpu) {
  & (Join-Path $testBuild 'vmf_diffuse.exe') $repairRoot $Bin --cpu | Tee-Object -FilePath (Join-Path $testBuild 'last_run_cpu.txt')
  if ($LASTEXITCODE -ne 0) { throw 'vMF diffuse CPU test failed' }
  return
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_vmf_diffuse (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'vmf_diffuse.exe') $repairRoot $Bin | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'vMF diffuse test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
