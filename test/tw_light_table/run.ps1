# The place table on the graphics card (tests.cpp, R-802 step W): its maker against the processor's, then Attila's 40 light
# shaders with its rule, under a shared ticket of tools\tw's GPU lock, then the helper's rt_lights, which writes the marker
# (dxc from bin). Every planted fault must be caught. amd64.
# -Before: src\games\twattila as it was before the rule (a folder; 'git archive' of the commit), the reference of "without the
# helper's answer nothing changes". -Out: the test program's folder. -Log: a renodx_light_records file ('' = night1's of 12-18;
# 'none' = without). -Step build (inside build_lock: everything but the card), then -Step run; without it both.
param([Parameter(Mandatory = $true)][string]$Before, [string]$Out = '', [string]$Log = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_light_table') (Split-Path -Leaf $repairRoot) }
if ($Log -eq '') { $Log = Join-Path $tools 'testbin\attila64_1124\ab_runs\20261218_033125_AB\1_B64P-lb18eidn1\renodx_light_records_1.bin' }
$twattila = Join-Path $repairRoot 'src\games\twattila'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
$good = Join-Path $Out 'good'
$cache = Join-Path $Out 'shaders'

if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  # tests.cpp against a copy of rt_light_table.hpp whose Fill has two faults, asleep until `table_fault` names one.
  $header = [IO.File]::ReadAllText((Join-Path $twattila 'rt_light_table.hpp')).Replace("`r`n", "`n")
  $header = $header.Replace('#include "./', '#include "' + ($twattila -replace '\\', '/') + '/')
  $edits = @(
    @("namespace twattila::light_table {`n`n", "namespace twattila::light_table {`n`ninline int table_fault = 0;`n`n"),
    @('      const std::array<uint32_t, 4> pass = {phase, count};', @'
      static UINT count_now = 0;
      static UINT count_before = 0;
      if (phase == RT_LIGHT_TABLE_COUNT) count_before = std::exchange(count_now, count);
      const std::array<uint32_t, 4> pass = {phase, (table_fault == 1) ? count_before : count};
'@.Replace("`r`n", "`n")),
    @('    native->ClearUnorderedAccessViewUint(', '    if (table_fault != 2) native->ClearUnorderedAccessViewUint(')
  )
  foreach ($edit in $edits) {
    if ($header.Split(@($edit[0]), [StringSplitOptions]::None).Count -ne 2) { throw "planted fault: its text is not there exactly once: $($edit[0])" }
    $header = $header.Replace($edit[0], $edit[1])
  }
  New-Item -ItemType Directory -Force -Path $good | Out-Null
  [IO.File]::WriteAllText("$good\rt_light_table.hpp", $header)
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "/I$good" "/I$twattila" (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$good\tests.obj" "/Fe:$good\light_table.exe" /link d3d11.lib d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'place table test compile failed' }

  & "$good\light_table.exe" compile $twattila $Before $cache
  if ($LASTEXITCODE -ne 0) { throw 'place table test: the light shaders do not build' }
}
if ($Step -eq 'build') { return }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = $null
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_light_table (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  $test = Start-Process -FilePath "$good\light_table.exe" -ArgumentList (@('table', "`"$cache`"") + $(if ($Log -ne 'none') { "`"$Log`"" })) -NoNewWindow -PassThru -RedirectStandardOutput "$Out\last_run_table.txt"
  $null = $test.Handle
  $stopped = -not $test.WaitForExit(120000)
  if ($stopped) { Stop-CardProgram $test }
  Get-Content -LiteralPath "$Out\last_run_table.txt"
  if ($stopped) { throw 'place table test stopped after 2 minutes (the table)' }
  if ($test.ExitCode -ne 0) { throw 'place table test failed (the table)' }
  $test = Start-Process -FilePath "$good\light_table.exe" -ArgumentList @('card', "`"$cache`"") -NoNewWindow -PassThru -RedirectStandardOutput "$Out\last_run.txt"
  $null = $test.Handle
  $stopped = -not $test.WaitForExit(120000)
  if ($stopped) { Stop-CardProgram $test }
  Get-Content -LiteralPath "$Out\last_run.txt"
  if ($stopped) { throw 'place table test stopped after 2 minutes' }
  if ($test.ExitCode -ne 0) { throw 'place table test failed (the card)' }
  $test = Start-Process -FilePath "$good\light_table.exe" -ArgumentList @('helper', "`"$repairRoot`"", "`"$(Join-Path $repairRoot 'bin')`"", "`"$Out\helper`"") -NoNewWindow -PassThru -RedirectStandardOutput "$Out\last_run_helper.txt"
  $null = $test.Handle
  $stopped = -not $test.WaitForExit(180000)
  if ($stopped) { Stop-CardProgram $test }
  Get-Content -LiteralPath "$Out\last_run_helper.txt"
  if ($stopped) { throw 'place table test stopped after 3 minutes' }
  if ($test.ExitCode -ne 0) { throw 'place table test failed (the helper)' }
} finally {
  Exit-GpuLock -Record $record
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
