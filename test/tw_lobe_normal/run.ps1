# The reflections' lobe normal and width on the card (R-2538, H2; tests.cpp has the bars and the planted faults). amd64.
# -Step build: the probe's seven builds and the exe (the build queue's part: build_lock.py run -- ... -Step build); -Step run: one
# dispatch each, under a shared ticket of tools/tw's GPU lock, stopped after -LimitSeconds. -Dxc: another dxc.exe than bin's.
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Dxc = '', [double]$NeedVramGb = 1, [double]$NeedRamGb = 1, [int]$LimitSeconds = 60)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path $out | Out-Null
if ($Step -eq 'build') {
  if ($Dxc -eq '') { $Dxc = Join-Path $root 'bin\dxc.exe' }
  $ErrorActionPreference = 'Continue'
  $builds = [ordered]@{shipped = ''; bend_sign = 'MUTANT_REFLECT_BEND_SIGN'; turn_001 = 'CONTROL_REFLECT_TURN_001'; narrow_lobe = 'MUTANT_NARROW_LOBE'; bend_donut = 'CONTROL_REFLECT_BEND_DONUT'; no_turn = 'MUTANT_REFLECT_NO_TURN'; no_lift = 'MUTANT_REFLECT_NO_LIFT'}
  foreach ($name in $builds.Keys) {
    $define = $(if ($builds[$name]) { @('-D', $builds[$name]) } else { @() })
    & $Dxc -nologo -T cs_6_5 -E main -O3 -WX @define -Fo "$out\$name.dxil" "$PSScriptRoot\probe.hlsl"
    if ($LASTEXITCODE -ne 0) { throw "dxc failed: $name" }
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX -Wno-missing-field-initializers "$PSScriptRoot\tests.cpp" /Fe:lobe_normal.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed' }
  'BUILT'
  exit 0
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1')
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_lobe_normal' -Kind shared -SettleS 0 -NeedVramGb $NeedVramGb -NeedRamGb $NeedRamGb
$code = 1
try {
  $watch = [Diagnostics.Stopwatch]::StartNew()
  $process = Start-Process -FilePath "$out\lobe_normal.exe" -ArgumentList "`"$out`"" -PassThru -NoNewWindow -RedirectStandardOutput "$out\last_run.txt" -RedirectStandardError "$out\last_run.err.txt"
  $null = $process.Handle
  if ($process.WaitForExit($LimitSeconds * 1000)) { $code = $process.ExitCode } else { Stop-CardProgram $process; "STOPPED at $LimitSeconds s" }
  Get-Content "$out\last_run.txt", "$out\last_run.err.txt"
  "$([math]::Round($watch.Elapsed.TotalSeconds, 1)) s, exit $code"
} finally {
  Exit-GpuLock -Record $record
}
exit $code
