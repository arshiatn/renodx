# The helper's surface normal against NVIDIA's own text on the card, at 3840 x 2160 (tests.cpp has the bars). amd64.
# -Step build: the kernels, the planted faults' (on a copy of the shaders with one text changed) and the exe (the build queue's part:
# build_lock.py run -- ... -Step build); -Step run: under a shared ticket of tools/tw's GPU lock, stopped after -LimitSeconds.
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Dxc = '', [double]$NeedVramGb = 1.5, [double]$NeedRamGb = 1.5, [int]$LimitSeconds = 60)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path $out | Out-Null
if ($Step -eq 'build') {
  if ($Dxc -eq '') { $Dxc = Join-Path $root 'bin\dxc.exe' }
  $faults = [ordered]@{
    fault_distance = @('dlaa_helper\rt_surface_normal.hlsli', '1.f / dot(place.xyz - eye, forward)', '1.f / place.w')
    fault_side     = @('depth_normal.hlsli', '(plus <= minus) ? after : before', '(plus <= minus) ? before : after')
  }
  foreach ($name in $faults.Keys) {
    $file, $from, $to = $faults[$name]
    $copy = "$out\$name"
    New-Item -ItemType Directory -Force -Path "$copy\src\games\twattila\dlaa_helper", "$copy\test\tw_surface_normal" | Out-Null
    Copy-Item "$root\src\games\twattila\*.h", "$root\src\games\twattila\*.hlsli" "$copy\src\games\twattila" -Force
    Copy-Item "$root\src\games\twattila\dlaa_helper\*.h", "$root\src\games\twattila\dlaa_helper\*.hlsli" "$copy\src\games\twattila\dlaa_helper" -Force
    Copy-Item "$PSScriptRoot\probe.hlsl" "$copy\test\tw_surface_normal" -Force
    $path = "$copy\src\games\twattila\$file"
    $text = [IO.File]::ReadAllText($path)
    if (($text.Length - $text.Replace($from, '').Length) -ne $from.Length) { throw "$name`: its text does not stand once in $file" }
    [IO.File]::WriteAllText($path, $text.Replace($from, $to))
  }
  $ErrorActionPreference = 'Continue'
  $kernels = @(@('places', "$root\src\games\twattila\rt_positions_eye.cs_5_0.hlsl"), @('judge', "$PSScriptRoot\judge.hlsl"), @('shipped', "$PSScriptRoot\probe.hlsl"),
               @('last_frame', "$PSScriptRoot\probe.hlsl", '-D', 'LAST_FRAME'), @('fault_distance', "$out\fault_distance\test\tw_surface_normal\probe.hlsl"),
               @('fault_side', "$out\fault_side\test\tw_surface_normal\probe.hlsl"))
  foreach ($kernel in $kernels) {
    $name, $source, $define = $kernel
    & $Dxc -nologo -T cs_6_5 -E main -O3 @define -Fo "$out\$name.dxil" $source
    if ($LASTEXITCODE -ne 0) { throw "dxc failed: $name" }
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX -Wno-missing-field-initializers "$PSScriptRoot\tests.cpp" /Fe:surface_normal.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed' }
  'BUILT'
  exit 0
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1')
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_surface_normal' -Kind shared -SettleS 0 -NeedVramGb $NeedVramGb -NeedRamGb $NeedRamGb
$code = 1
try {
  $watch = [Diagnostics.Stopwatch]::StartNew()
  $process = Start-Process -FilePath "$out\surface_normal.exe" -ArgumentList "`"$out`"" -PassThru -NoNewWindow -RedirectStandardOutput "$out\last_run.txt" -RedirectStandardError "$out\last_run.err.txt"
  $null = $process.Handle
  if ($process.WaitForExit($LimitSeconds * 1000)) { $code = $process.ExitCode } else { Stop-CardProgram $process; "STOPPED at $LimitSeconds s" }
  Get-Content "$out\last_run.txt", "$out\last_run.err.txt"
  "$([math]::Round($watch.Elapsed.TotalSeconds, 1)) s, exit $code"
} finally {
  Exit-GpuLock -Record $record
}
exit $code
