# Rome II's replaced shaders on the GPU (tests.cpp): the water's screen-space reflections (waterreflection00) below 100% and
# Reflection Quality, the HBAO resolve (ssao01) under the rays' AO, the build before the change (-Before: a git revision) against the working tree's, both compiled
# here with the build's flags. -BuildDir: where the test exe and the csos go (default build\tw_rome2_shaders_test_amd64).
# amd64 (the shaders are the same bytes as the add-on's). -Before's default e1fb9b98c^: the build before Rome II parity 2-1's
# water reflections, whose older code part 2's CONTROLS need (837d9f06b's proof ran with it; at HEAD before = after and
# they cannot catch).
# -Step build: everything but the card's run (inside build_lock.py run -- this); -Step run: that one.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock).
# -NoLock: the caller already holds the GPU lock.
param([string]$Before = 'e1fb9b98c^', [string]$BuildDir = '', [string]$Lock = '', [switch]$NoLock,
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($BuildDir -eq '') { $BuildDir = Join-Path $repairRoot 'build\tw_rome2_shaders_test_amd64' }
$testRoot = Join-Path $repairRoot 'test\tw_rome2_shaders'
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
if ($Step -ne 'run') {
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $BuildDir
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:rome2_shaders.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Rome II shader test compile failed' }
# The shader before (src from -Before) and after (the working tree), with the build's fxc flags.
$shaders = @(@{ Source = 'src\games\twrome2\shaders\waterreflection00_0x7C9C8ECF.ps_5_0.hlsl'; Name = '' },
             @{ Source = 'src\games\twrome2\shaders\ssao01_0x1ED22F9C.ps_5_0.hlsl'; Name = 'ambient_' })
$beforeRoot = Join-Path $BuildDir 'before'
if (Test-Path -LiteralPath $beforeRoot) { Remove-Item -LiteralPath $beforeRoot -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $beforeRoot | Out-Null
& git -C $repairRoot archive --format=tar -o (Join-Path $BuildDir 'before.tar') $Before src/games/twrome2 src/games/twattila src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf (Join-Path $BuildDir 'before.tar') -C $beforeRoot
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$fxc = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe'
foreach ($shader in $shaders) {
  foreach ($side in @(@{ Root = $beforeRoot; Out = "$($shader.Name)before.cso" }, @{ Root = $repairRoot; Out = "$($shader.Name)after.cso" })) {
    # Its warnings go to stderr: not errors here (the exit code is).
    $ErrorActionPreference = 'Continue'
    & $fxc -nologo -T ps_5_0 -E main -O3 -Gec -DNDEBUG -Fo (Join-Path $BuildDir $side.Out) (Join-Path $side.Root $shader.Source) 2>$null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($side.Out)" }
  }
}
# R-665's planted fault: the hierarchical march's 2048 steps left in.
$text = [IO.File]::ReadAllText((Join-Path $repairRoot $shaders[0].Source))
$cap = '(uint)clamp(128.f * quality, 32.f, 1024.f)'
if (([regex]::Matches($text, [regex]::Escape($cap))).Count -ne 1) { throw "not there exactly once: $cap" }
$planted = Join-Path $repairRoot 'src\games\twrome2\shaders\planted_cap.tmp'
[IO.File]::WriteAllText($planted, $text.Replace($cap, '(uint)clamp(128.f * quality, 32.f, 2048.f)'))
try {
  $ErrorActionPreference = 'Continue'
  & $fxc -nologo -T ps_5_0 -E main -O3 -Gec -DNDEBUG -Fo (Join-Path $BuildDir 'planted_cap.cso') $planted 2>$null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw 'fxc failed: planted_cap.cso' }
} finally {
  Remove-Item -LiteralPath $planted
}
if ($Step -eq 'build') { 'BUILT'; return }
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rome2_shaders (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
  & (Join-Path $BuildDir 'rome2_shaders.exe') (Join-Path $BuildDir 'before.cso') (Join-Path $BuildDir 'after.cso') `
      (Join-Path $BuildDir 'ambient_before.cso') (Join-Path $BuildDir 'ambient_after.cso') (Join-Path $BuildDir 'planted_cap.cso') | Tee-Object -FilePath (Join-Path $BuildDir 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Rome II shader test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
