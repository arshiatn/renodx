# GT-VBGI's scalar Light Bounce against exact references (tests.cpp, R-977 / R-1959's gate) at 3840 x 2160, on the graphics card
# only, under a shared, declared GPU ticket. The shaders are compiled into a cache before the ticket. A run is stopped at
# -LimitMinutes. The gate for the arms in question: -TestArgs '--trim'.
# C0 and every arm compile from a snapshot of src\games\twattila at $TraceCommit (today's
# trace, read from git, d_r1959_vbgi_1217 sec. 6.3 C0), so the gate does not move when the shipped trace changes.
# -SkipBuild: run the built exe again; -BuildOnly: build, no run. -TestArgs: passed on (--frames N, --blocks letters,
# --scene N, --first: a smoke run); gate.py joins the logs of a gate run in parts (--blocks A --scene 0, ...).
# -Scale 2 or 1 (with a -TestBuild of its own): the trace at Half or Full, for --shipped with --frame alone.
# -TestBuild: the folder of the exe and the snapshot (default testbin\tw_bounce_reference\<worktree>). The run waits between draws
# while tools\tw\quiet_run.lock exists (RENODX_TW_QUIET_LOCK).
param(
  [string]$TraceCommit = '91dc83c19',
  [string]$Log = '',
  [switch]$SkipBuild,
  [switch]$BuildOnly,
  [double]$LimitMinutes = 10,
  [double]$LockTimeoutS = 7200,
  [string]$TestBuild = '',
  [ValidateSet(1, 2, 4)][int]$Scale = 4,
  [string[]]$TestArgs = @()
)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bounce_reference'
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($TestBuild -eq '') { $TestBuild = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_reference') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $TestBuild | Out-Null
if ($Log -eq '') { $Log = Join-Path $TestBuild 'last_run.txt' }

# The shader snapshot: src\games\twattila at $TraceCommit (git archive).
$snapshot = Join-Path $TestBuild "trace_$TraceCommit"
if (-not (Test-Path -LiteralPath (Join-Path $snapshot 'src\games\twattila\light_bounce_trace.hlsli'))) {
  New-Item -ItemType Directory -Force -Path $snapshot | Out-Null
  $archive = Join-Path $TestBuild "trace_$TraceCommit.tar"
  & git -C $repairRoot archive --format=tar --output=$archive $TraceCommit 'src/games/twattila'
  if ($LASTEXITCODE -ne 0) { throw "git archive $TraceCommit failed" }
  # Windows' own tar: Git Bash's (first on its PATH) reads C: as a host's name.
  & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $snapshot
  if ($LASTEXITCODE -ne 0) { throw 'snapshot not extracted' }
  Remove-Item -LiteralPath $archive
}
$shaders = Join-Path $snapshot 'src\games\twattila'
# tests.cpp fills today's LightBounceConstants (--shipped's shaders read it too). The snapshot's shaders find their constants in it while
# the snapshot's fields stand first in it, in their order; newer ones stand behind them, in place of its paddings, which none of its
# shaders reads.
$fields = { param($path)
  $struct = [regex]::Match((Get-Content -Raw -LiteralPath $path), '(?s)\nstruct LightBounceConstants \{(.*?)\n\};').Groups[1].Value
  [regex]::Matches($struct, '(?m)^[ \t]*(\w+[ \t]+\w+(\[\w+\])?);') | ForEach-Object { $_.Groups[1].Value } }
$snapshotFields = @(& $fields (Join-Path $shaders 'light_bounce.h')) -notmatch '^float padding\d$'
$compiledFields = @(& $fields (Join-Path $repairRoot 'src\games\twattila\light_bounce.h')) | Select-Object -First $snapshotFields.Count
if ($snapshotFields.Count -eq 0 -or ($snapshotFields -join '; ') -cne ($compiledFields -join '; ')) {
  throw "the fields of light_bounce.h at $TraceCommit do not stand first in the one tests.cpp compiles: its shaders would read other constants"
}
foreach ($file in 'light_bounce_trace.hlsli', 'bitmask.hlsli') {
  $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $shaders $file)).Hash.Substring(0, 8).ToLower()
  "snapshot $TraceCommit $file sha8 $hash"
}

if (-not $SkipBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $TestBuild
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "/DBOUNCE_SCALE=$Scale" "$testRoot\tests.cpp" /Fe:bounce_reference.exe /link d3d11.lib d3dcompiler.lib dxguid.lib dxgi.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'Light Bounce reference test compile failed' }
  $ErrorActionPreference = 'Stop'
}
if ($BuildOnly) { return }

$env:RENODX_TW_QUIET_LOCK = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\quiet_run.lock'
$env:RENODX_TW_SHADER_CACHE = Join-Path $TestBuild 'cso'
New-Item -ItemType Directory -Force -Path $env:RENODX_TW_SHADER_CACHE | Out-Null
$exe = Join-Path $TestBuild 'bounce_reference.exe'
$sha = (Get-FileHash -Algorithm SHA256 -LiteralPath $exe).Hash.Substring(0, 8).ToLower()
$ErrorActionPreference = 'Continue'
# The compiler's work, before the ticket: nothing is drawn.
& $exe $shaders @TestArgs --compile | Select-Object -Last 1
if ($LASTEXITCODE -ne 0) { throw "shaders not compiled: exit $LASTEXITCODE" }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 2 -TimeoutS $LockTimeoutS -Note "tw_bounce_reference $($TestArgs -join ' '), untimed, limit $LimitMinutes min"
try {
  $started = Get-Date
  $process = Start-Process -FilePath $exe -NoNewWindow -PassThru -RedirectStandardOutput "$Log.out" -RedirectStandardError "$Log.err" -ArgumentList (@("`"$shaders`"") + $TestArgs)
  $null = $process.Handle
  $code = 'stopped at the limit'
  if ($process.WaitForExit([int]($LimitMinutes * 60000))) { $code = $process.ExitCode } else { $process.Kill(); $process.WaitForExit() }
  $seconds = [int]((Get-Date) - $started).TotalSeconds
} finally {
  Exit-GpuLock -Record $record | Out-Null
}
$text = "exe $sha part $($TestArgs -join ' ') $($started.ToString('MM-dd HH:mm:ss'))`n" + [System.IO.File]::ReadAllText("$Log.out") + [System.IO.File]::ReadAllText("$Log.err")
[System.IO.File]::WriteAllText($Log, ($text -replace "`r`n", "`n") + "== bounce_reference exit $code`n")
Remove-Item -LiteralPath "$Log.out", "$Log.err"
Get-Content -LiteralPath $Log -Tail 3
"$seconds s on the card"
if ($code -ne 0) { throw "Light Bounce reference test: exit $code (0 VALID, 1 NOT VALID, 2 smoke)" }
