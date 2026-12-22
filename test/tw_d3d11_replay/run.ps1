# The D3D11 pass replay (replay.cpp; d3d11_pass_speed.md 3.3) built for x86 or amd64 into the test-exe folder, the Bend
# race-map csos (sss_bend*.cs_5_0.hlsl with BEND_SSS_RACE_MAP, the add-ons' fxc flags; with the PCSS soft form, its reach
# probe test\tw_sss_pcss\sss_soft_reach.cs_5_0.hlsl for SoftReach) beside it. Needs the add-on's
# embedded shaders (build32\twattila.include for x86, build\twattila.include for amd64: build renodx-twattila first).
#   run.ps1                                         builds amd64, then the self test on the GPU (its own 3840 x 2160 frames;
#                                                   dumps in <out>\amd64\self_test ~17 GB; race map ~3.2 GB VRAM; RAM
#                                                   ~9 GB: a frame's blobs 2.7 + a control's copy 2.7 + race readback 3.2)
#   run.ps1 -Architecture x86 -BuildOnly -Out <dir> x86 is build-only: a 4K race map passes x86's 1 GiB (BindRaceMap
#                                                   refuses it), so this script refuses its runs
#   run.ps1 -Arguments '--exact','D:\Dev\d11_dumps\...\frame_000123'
#   run.ps1 -BuildOnly -Out <folder>                builds the csos and replay.exe there, runs nothing
# -RaceSlots: the race map's writer slots a pixel (BEND_SSS_RACE_SLOTS, even, 2..20: at 4K more than 20 make each half
# pass 2 GB, which CreateBuffer refuses), for the csos (race_map_s<N>\ and race_map_s<N>_all\, the only folder names
# replay.exe takes) and replay.exe alike.
# Beside the exe: includes.txt, the repository's files replay.cpp includes (clang-cl /showIncludes), and a printed line of
# those changed since the capture's commit (620049332: a report, never a verdict; d3d11_draw_replay.md 2.3). C++ includes
# only: the embedded shaders' HLSL sources (the embeds are built from them) never appear in it.
# x86 in a worktree: build32\twattila.include may be a junction to build\twattila.include (d1_1129's: the embeds are the
# same bytes); remove it as a link alone (cmd /c rmdir) before any recursive delete there.
# -Lock: a shared ticket of tools/tw's GPU lock while replay.exe runs (another lock file; '' = the default gpu_job.lock
# ticket; --time: an exclusive one, GPU timing runs alone); none with -Warp (or RENODX_TW_TEST_WARP=1) or --profile (no
# device). -NoLock: the caller already holds the GPU lock.
# -TracedGiForm: replay.cpp with Attila 64's RENODX_TW_TRACED_GI_FORM (R-2385: the module's composite, which --arms needs; the
# recorded dumps' own checks are of the form without it).
# -NotAfter 'HH:mm' (PC clock, today): replay.exe never starts past it (exit 3; checked before and after the lock).
# -RamFloorGB: the lock is asked for only with that much physical RAM free (checked every 30 s until -NotAfter).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [switch]$Warp, [string[]]$Arguments, [switch]$BuildOnly,
      [string]$Lock = '', [switch]$NoLock, [string]$NotAfter = '', [double]$RamFloorGB = 0,
      [ValidateScript({ $_ -ge 2 -and $_ -le 20 -and $_ % 2 -eq 0 })][int]$RaceSlots = 16,
      [switch]$TracedGiForm, [string]$Out = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\d11i_\replay')
$ErrorActionPreference = 'Stop'
# A build-only run never replaces the default folder's exe (other rounds' runs use it): it names its own.
if ($BuildOnly -and -not $PSBoundParameters.ContainsKey('Out')) { throw '-BuildOnly needs -Out' }
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$build = Join-Path $Out $Architecture
New-Item -ItemType Directory -Force -Path $build | Out-Null
$include = Join-Path $repoRoot $(if ($Architecture -eq 'x86') { 'build32\twattila.include' } else { 'build\twattila.include' })
if (-not (Test-Path -LiteralPath $include)) { throw "No $include (build renodx-twattila for $Architecture first)" }
$cache = Join-Path $repoRoot $(if ($Architecture -eq 'x86') { 'build32\CMakeCache.txt' } else { 'build\CMakeCache.txt' })
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value

# The race-map build: every Bend wrapper (both S1 groupshared tiers) as the add-on compiles them, plus the define; once as
# the source writes (race_map_s<N>) and once with BEND_SSS_ALL_WRITES (race_map_s<N>_all: every thread writes its pixel, as
# before R-621's one writer a pixel; d8_bend_tile_ownership.md 4). replay.exe gets the _all folder: its race pixels are the
# old writes' (the game's dumps and the controls hold those), and the real build must give one writer's tuple there.
$common = @('/D', '__SHADER_TARGET_MAJOR=5', '/D', '__SHADER_TARGET_MINOR=0', '/DNDEBUG', '/Gec', '/nologo', '/O3', '/Qstrip_reflect', '-T', 'cs_5_0')
$flags = $common + @('-E', 'main', '/D', 'BEND_SSS_RACE_MAP', '/D', "BEND_SSS_RACE_SLOTS=$RaceSlots")
$csos = Join-Path $build "race_map_s${RaceSlots}_all"
foreach ($variant in @(@{ Folder = (Join-Path $build "race_map_s$RaceSlots"); Defines = @() }, @{ Folder = $csos; Defines = @('/D', 'BEND_SSS_ALL_WRITES') })) {
  New-Item -ItemType Directory -Force -Path $variant.Folder | Out-Null
  foreach ($shader in Get-ChildItem -LiteralPath (Join-Path $repoRoot 'src\games\twattila') -Filter 'sss_bend*.cs_5_0.hlsl') {
    $name = $shader.Name -replace '\.cs_5_0\.hlsl$', ''
    # Native tools' warnings on stderr are not errors (their exit codes are checked).
    $ErrorActionPreference = 'Continue'
    & $fxc $shader.FullName @flags @($variant.Defines) -Fo (Join-Path $variant.Folder "$name.race_map.cso") 2>&1 | Out-Null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($shader.Name) with BEND_SSS_RACE_MAP $($variant.Defines -join ' ')" }
  }
  # The PCSS soft form's reach probe beside them (an add-on that embeds sss_soft_pcss: replay.cpp's SOFT_READS_SUN), for
  # SoftReach: the shipped pass reading a mark beside each penumbra and occlusion read (test\tw_sss_pcss).
  if (Test-Path -LiteralPath (Join-Path $include 'embed\sss_soft_pcss.h')) {
    $ErrorActionPreference = 'Continue'
    & $fxc (Join-Path $repoRoot 'test\tw_sss_pcss\sss_soft_reach.cs_5_0.hlsl') @common '-E' 'reach' '/I' (Join-Path $repoRoot 'src\games\twattila') `
      -Fo (Join-Path $variant.Folder 'sss_soft_reach.race_map.cso') 2>&1 | Out-Null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw 'fxc failed: sss_soft_reach.cs_5_0.hlsl' }
  }
}

$nvapi = Join-Path $repoRoot 'build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
if (-not (Test-Path -LiteralPath (Join-Path $nvapi 'nvapi.h'))) { $nvapi = 'D:\Dev\renodx\build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e' }
$nvapiLib = Join-Path $nvapi $(if ($Architecture -eq 'x86') { 'x86\nvapi.lib' } else { 'amd64\nvapi64.lib' })
# --log-shaders detours the context's draw and dispatch bodies (replay.cpp's shader log).
$detoursLib = Join-Path $repoRoot $(if ($Architecture -eq 'x86') { 'external\Detours\lib.X86\detours.lib' } else { 'external\Detours\lib.X64\detours.lib' })
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation | Out-Null
Push-Location -LiteralPath $build
try {
  $ErrorActionPreference = 'Continue'
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  $source = Join-Path $PSScriptRoot 'replay.cpp'
  $form = @(if ($TracedGiForm) { '/DRENODX_TW_TRACED_GI_FORM' })
  $compiled = & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "/DBEND_SSS_RACE_SLOTS=$RaceSlots" -Wno-deprecated-declarations @form `
    /showIncludes /I $repoRoot /I $include /I "$repoRoot\external\reshade" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\Detours\include" `
    /I "$repoRoot\external\gtl\include" /I "$repoRoot\external\json\include" /I $nvapi $source /Fe:replay.exe `
    /link /OPT:REF /OPT:ICF advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib $nvapiLib $detoursLib 2>&1
  $exitCode = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  # The include lines into includes.txt (the repository's files, repository-relative), the other lines printed.
  $included = @($source)
  foreach ($line in $compiled) {
    if ("$line" -match '^Note: including file:\s*(.+)$') { $included += $Matches[1].Trim() } else { Write-Host "$line" }
  }
  if ($exitCode -ne 0) { throw 'replay compile failed' }
  $rootPrefix = $repoRoot.TrimEnd('\') + '\'
  $files = @($included | ForEach-Object { [System.IO.Path]::GetFullPath($_) } |
             Where-Object { $_.StartsWith($rootPrefix, [System.StringComparison]::OrdinalIgnoreCase) } |
             ForEach-Object { $_.Substring($rootPrefix.Length).Replace('\', '/') } | Sort-Object -Unique)
  Set-Content -LiteralPath (Join-Path $build 'includes.txt') -Value $files -Encoding utf8
  # The submodules' and build folders' files are not this repository's (git refuses a path inside a submodule).
  $tracked = @($files | Where-Object { $_ -notmatch '^(external|build[^/]*)/' })
  $changed = @(& git -C $repoRoot diff --ignore-submodules=all --name-only 620049332..HEAD -- @tracked)
  "changed since 620049332: $(if ($changed) { $changed -join ' ' } else { 'none' })"
  '  (C++ includes only: the embedded shaders'' HLSL sources are not in that list)'
} finally {
  Pop-Location
}
$exe = Join-Path $build 'replay.exe'
if ($BuildOnly) { exit 0 }
if ($Architecture -eq 'x86') { throw 'x86 is build-only (-BuildOnly): a 4K race map passes its 1 GiB' }
if (-not $Arguments) { $Arguments = @('--self-test', (Join-Path $build 'self_test')) }
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) { $Arguments += '--warp' }
if ($Arguments[0] -ne '--profile') { $Arguments += @('--race-map', $csos) }
# The RAM floor before the lock (a wait for RAM never holds a GPU ticket); -NotAfter checked again once the lock is in.
$deadline = if ($NotAfter) { [datetime]::ParseExact($NotAfter, 'HH:mm', $null) } else { [datetime]::MaxValue }
while ($true) {
  if ((Get-Date) -gt $deadline) { "Past -NotAfter $NotAfter`: replay.exe not started."; exit 3 }
  $freeGB = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB
  if ($freeGB -ge $RamFloorGB) { break }
  '{0:HH:mm:ss} {1:N1} GB RAM free, under -RamFloorGB {2}: waiting' -f (Get-Date), $freeGB, $RamFloorGB
  Start-Sleep -Seconds 30
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
  'The WARP run: no lock.'
} elseif ($Arguments[0] -eq '--profile') {
  'The profile run (no device): no lock.'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  if ($Arguments[0] -in '--time', '--arms') {
    $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_d3d11_replay $($Arguments[0]) (GPU)" -Kind exclusive -Lock $Lock
  } else {
    # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_d3d11_replay (GPU)' -Kind shared -SettleS 0 -Lock $Lock
  }
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  if ((Get-Date) -gt $deadline) { "Past -NotAfter $NotAfter (the lock came late): replay.exe not started."; exit 3 }
  & $exe @Arguments
  $exitCode = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
exit $exitCode
