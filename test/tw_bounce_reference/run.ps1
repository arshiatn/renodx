# GT-VBGI's scalar Light Bounce against exact references (tests.cpp, R-977 / R-1959's gate): on WARP (CPU) at
# 3840 x 2160, no GPU lock. C0 and every arm compile from a snapshot of src\games\twattila at $TraceCommit (today's
# trace, read from git, d_r1959_vbgi_1217 sec. 6.3 C0), so the gate does not move when the shipped trace changes.
# -SkipBuild: run the built exe again; -BuildOnly: build, no run. -TestArgs: passed on (--frames N, --blocks letters,
# --scene N, --first: a smoke run); gate.py joins the logs of a gate run in parts (--blocks A --scene 0, ...).
# -TestBuild: the folder of the exe and the snapshot (default testbin\tw_bounce_reference). The run waits between draws
# while tools\tw\quiet_run.lock exists (RENODX_TW_QUIET_LOCK).
param(
  [string]$TraceCommit = '91dc83c19',
  [string]$Log = '',
  [switch]$SkipBuild,
  [switch]$BuildOnly,
  [string]$TestBuild = '',
  [string[]]$TestArgs = @()
)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bounce_reference'
# Test programs only in the maintainer's excluded folder.
if ($TestBuild -eq '') { $TestBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_reference' }
New-Item -ItemType Directory -Force -Path $TestBuild | Out-Null
if ($Log -eq '') { $Log = Join-Path $TestBuild 'last_run.txt' }

# The shader snapshot: src\games\twattila at $TraceCommit (git archive), its light_bounce.h the one the test compiles.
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
$snapshotHeader = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $shaders 'light_bounce.h')).Hash
$compiledHeader = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $repairRoot 'src\games\twattila\light_bounce.h')).Hash
# Line ends (git's checkout) and comments may differ: compare the code alone.
$normalize = { param($path) ((Get-Content -Raw -LiteralPath $path) -replace "`r`n", "`n") -replace '[ \t]*//[^\n]*', '' }
if ($snapshotHeader -ne $compiledHeader -and (& $normalize (Join-Path $shaders 'light_bounce.h')) -ne (& $normalize (Join-Path $repairRoot 'src\games\twattila\light_bounce.h'))) {
  throw "light_bounce.h at $TraceCommit is not the one tests.cpp compiles: LightBounceConstants may differ"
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
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:bounce_reference.exe /link d3d11.lib d3dcompiler.lib dxguid.lib dxgi.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'Light Bounce reference test compile failed' }
  $ErrorActionPreference = 'Stop'
}
if ($BuildOnly) { return }

# The 4K WARP run: at least 7 GB free (the PC's RAM floor for GPU-sized jobs).
$freeMb = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($freeMb -lt 7168) { throw "only $freeMb MB free: the WARP run needs 7 GB" }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = '1'
$env:RENODX_TW_QUIET_LOCK = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\quiet_run.lock'
$ErrorActionPreference = 'Continue'
try {
  # The log as UTF-8 (Tee-Object writes UTF-16 in Windows PowerShell), line by line so it can be read while it runs.
  [System.IO.File]::WriteAllText($Log, '')
  & (Join-Path $TestBuild 'bounce_reference.exe') $shaders @TestArgs 2>&1 | ForEach-Object {
    $line = "$_"
    $line
    [System.IO.File]::AppendAllText($Log, $line + "`n")
  }
  $code = $LASTEXITCODE
  "== bounce_reference exit $code"
  [System.IO.File]::AppendAllText($Log, "== bounce_reference exit $code`n")
  if ($code -ne 0) { throw "Light Bounce reference test: exit $code (0 VALID, 1 NOT VALID, 2 smoke)" }
} finally {
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
