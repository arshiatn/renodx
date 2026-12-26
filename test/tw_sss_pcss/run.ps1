# Softer Away from the Caster in Fernando 2005's whole form (tests.cpp: the bars there) on the graphics card at 3840 x 2160.
# -Step build (through tools\tw\lab\build_lock.py): the disks as poisson_disks.py makes them (B1's text), byte gate H
# (tw_motion_guard's: every add-on shader whose includes reach an HLSL file changed since $GateBase compiles to the same
# bytes from this tree and from $GateBase's files; none is meant to change; sss_soft_pcss.cs_5_0.hlsl is new: it must compile;
# only this pass's files count as changed ($GateFiles): another lane's changes are this tree's text on both sides),
# the planted faults (sss_soft.hlsli with one line changed each: tests.cpp FAULTS), the two passes' csos with the build's fxc flags, R1's probe (basis.cs_5_0.hlsl, entry basis) on this tree's
# sss_soft_pcss and on $ControlBase's five files (its CONTROL), the reach probe (sss_soft_reach.cs_5_0.hlsl: compiled
# here as a check; tw_d3d11_replay's run.ps1 builds its own) and the test exe (clang-cl, amd64) in
# tools\tw\testbin\tw_sss_pcss\<worktree> (the maintainer's excluded folder) or -OutDir. -Step run (outside the build lock; under a
# shared ticket of tools\tw's GPU lock, -NoLock: the caller holds it): the exe, its log run.log there. -Step all: both. -DryRun: the build step, then the plan,
# no run.
# -Step time (the quiet window's job, after -Step build; no agent beside it): both passes' GPU time on the hardware GPU at
# 4K (tests.exe --time, no bar: the cost reported) under an exclusive ticket of tools\tw's GPU lock, log time.log there.
# -Step time -DryRun: tests.exe --time-dry (a shared ticket, numbers meaningless), log time_dry.log.
# -Step march (after -Step build, under a shared ticket): tests.exe --march, log march.log: the pass behind the add-on's own march (sss_setup,
# sss_bend_extended_find) with its first shadowing sample as the blocker against its last one (BEND_SSS_FIND_LAST, R-2391).
param([ValidateSet('build', 'run', 'all', 'time', 'march')][string]$Step = 'all', [string]$GateBase = 'a213382b8', [string]$ControlBase = '50a59ee90',
      [switch]$DryRun, [string]$OutDir = '', [switch]$NoLock)
$ExpectedMinutes, $LimitSeconds = 2, 300
$GateFiles = '^src/games/twattila/sss_(soft|view|sun|setup|upsample)[^/]*\.hlsli?$'
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sss_pcss') (Split-Path -Leaf $repairRoot) }
$header = Join-Path $repairRoot 'src\games\twattila\sss_soft.hlsli'
$fxc = Join-Path $repairRoot 'bin\fxc.exe'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

# CMakeLists.txt's fxc flags (/D __SHADER_TARGET_MAJOR / MINOR, /DNDEBUG, /Gec below 5_1); its warnings on stderr are no error.
# -Entry / -Include: a test probe's entry and the folder its include resolves in.
function Invoke-Fxc([string]$Source, [string]$Target, [string]$Out, [string]$Entry = 'main', [string]$Include = '', [string[]]$Defines = @()) {
  $major, $minor = $Target.Substring(3, 1), $Target.Substring(5, 1)
  $flags = @('/D', "__SHADER_TARGET_MAJOR=$major", '/D', "__SHADER_TARGET_MINOR=$minor", '/DNDEBUG')
  if ([int]$major -lt 5 -or $minor -eq '0') { $flags += '/Gec' }
  if ($Include) { $flags += @('/I', $Include) }
  foreach ($define in $Defines) { $flags += @('/D', $define) }
  $ErrorActionPreference = 'Continue'
  $output = & $fxc $Source -T $Target @flags /nologo /O3 /Qstrip_reflect -E $Entry -Fo $Out 2>&1
  if ($LASTEXITCODE -ne 0) { throw "fxc $Source failed: $($output -join ' ')" }
}

# The exe with `Arguments`, each line shown and appended to `Log` as UTF-8 while it runs (a monitor can grep it;
# PowerShell 5.1's Tee-Object writes UTF-16); its exit code returned.
function Invoke-Logged([string]$Log, [string[]]$Arguments) {
  [IO.File]::WriteAllText($Log, '')
  & $exe @Arguments 2>&1 | ForEach-Object { $line = "$_"; [Console]::Out.WriteLine($line); [IO.File]::AppendAllText($Log, $line + [Environment]::NewLine) }
  return $LASTEXITCODE
}

if ($Step -eq 'build' -or $Step -eq 'all') {
  # B1's text: the arrays in sss_soft.hlsli are poisson_disks.py's.
  $made = @(& python -I -B (Join-Path $PSScriptRoot 'poisson_disks.py') | Where-Object { $_ -match '^\s+float2\(' } | ForEach-Object { $_.Trim() })
  if ($LASTEXITCODE -ne 0) { throw 'poisson_disks.py failed' }
  $held = @(Get-Content -LiteralPath $header | Where-Object { $_ -match '^\s+float2\(\d|^\s+float2\(-' } | ForEach-Object { $_.Trim() })
  if ($made.Count -ne 25 -or (Compare-Object $made $held -SyncWindow 0)) { throw "the disks in $header are not poisson_disks.py's" }
  'the disks: poisson_disks.py''s (25 lines)'

  # Byte gate H: the include graph of every HLSL file under src (an include resolves from its file's folder).
  $includePattern = [regex]'(?m)^\s*#\s*include\s+"([^"]+)"'
  $includes = @{}
  foreach ($file in Get-ChildItem -LiteralPath (Join-Path $repairRoot 'src') -Recurse -File -Include '*.hlsl', '*.hlsli', '*.h') {
    $includes[$file.FullName] = @($includePattern.Matches([IO.File]::ReadAllText($file.FullName)) |
      ForEach-Object { [IO.Path]::GetFullPath((Join-Path $file.DirectoryName $_.Groups[1].Value)) })
  }
  $changed = @{}
  foreach ($path in @(& git -C $repairRoot diff --name-only $GateBase -- src | Where-Object { $_ -match $GateFiles })) {
    $changed[[IO.Path]::GetFullPath((Join-Path $repairRoot $path))] = $path
  }
  $added = @((@(& git -C $repairRoot diff --name-only --diff-filter=A $GateBase -- src) +
              @(& git -C $repairRoot ls-files --others --exclude-standard -- src)) | Where-Object { $_ -match $GateFiles })
  $newShaders = @('sss_soft_pcss.cs_5_0.hlsl')
  $units = [Collections.Generic.List[object]]::new()
  foreach ($file in $includes.Keys) {
    $name = Split-Path -Leaf $file
    if ($name -notmatch '\.([pcv]s)_(\d)_(\d|x)\.hlsl$' -or (Split-Path -Leaf (Split-Path -Parent $file)).StartsWith('.')) { continue }
    $target, $major, $minor = "$($Matches[1])_$($Matches[2])_$($Matches[3])", $Matches[2], $Matches[3]
    $isNew = $newShaders -contains $name
    $closure = @{ $file = $true }
    $queue = [Collections.Generic.Queue[string]]::new()
    $queue.Enqueue($file)
    while ($queue.Count) {
      foreach ($included in @($includes[$queue.Dequeue()])) {
        if ($included -and (Test-Path -LiteralPath $included) -and -not $closure.ContainsKey($included)) {
          $closure[$included] = $true
          $queue.Enqueue($included)
        }
      }
    }
    if (-not $isNew -and -not @($closure.Keys | Where-Object { $changed.ContainsKey($_) }).Count) { continue }
    if ([int]$major -ge 6 -or $minor -eq 'x') { throw "$file reaches a changed file and is a dxc shader: not in this gate" }
    $units.Add([pscustomobject]@{ File = $file; Target = $target; Closure = @($closure.Keys); New = $isNew })
  }
  $gateSource = Join-Path $testBuild 'gate_src'
  $gateOut = Join-Path $testBuild 'gate_cso'
  foreach ($folder in @($gateSource, $gateOut)) { if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force } }
  New-Item -ItemType Directory -Force -Path $gateSource, $gateOut | Out-Null
  foreach ($path in @($units | Where-Object { -not $_.New } | ForEach-Object { $_.Closure } | Sort-Object -Unique)) {
    $relative = $path.Substring($repairRoot.Length + 1)
    $copy = Join-Path $gateSource $relative
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $copy) | Out-Null
    if ($changed.ContainsKey($path)) {
      # A new include (sss_view / sss_sun: code moved out of base shaders): the base's own text doesn't include it; the
      # bytes below still say whether the move changed anything.
      if ($added -contains $changed[$path]) { continue }
      $baseText = (& git -C $repairRoot show "${GateBase}:$($changed[$path])") -join "`n"
      if ($LASTEXITCODE -ne 0) { throw "git show ${GateBase}:$($changed[$path]) failed" }
      [IO.File]::WriteAllText($copy, $baseText + "`n")
    } else {
      Copy-Item -LiteralPath $path -Destination $copy
    }
  }
  $differ = @()
  foreach ($unit in $units) {
    $relative = $unit.File.Substring($repairRoot.Length + 1)
    $flat = $relative -replace '\\', '__'
    Invoke-Fxc $unit.File $unit.Target (Join-Path $gateOut "tree__$flat.cso")
    if ($unit.New) { "  new, compiles: $relative"; continue }
    Invoke-Fxc (Join-Path $gateSource $relative) $unit.Target (Join-Path $gateOut "base__$flat.cso")
    $treeBytes = [IO.File]::ReadAllBytes((Join-Path $gateOut "tree__$flat.cso"))
    $baseBytes = [IO.File]::ReadAllBytes((Join-Path $gateOut "base__$flat.cso"))
    if ($treeBytes.Length -eq $baseBytes.Length -and [Linq.Enumerable]::SequenceEqual([byte[]]$treeBytes, [byte[]]$baseBytes)) {
      "  byte-equal: $relative"
    } else {
      "  DIFFERS: $relative"
      $differ += $relative
    }
  }
  Remove-Item -LiteralPath $gateSource, $gateOut -Recurse -Force
  $old = @($units | Where-Object { -not $_.New }).Count
  if ($differ.Count -or ($changed.Count -and -not $old)) { throw "byte gate H FAIL: $($differ.Count) of $old shaders differ from ${GateBase}'s" }
  "PASS byte gate H (B7): $old shaders byte-equal to ${GateBase}'s, $(@($units | Where-Object { $_.New }).Count) new; changed: $(@($changed.Values) -join ', ')"

  # The two passes as the add-on embeds them, R1's probe on this tree and on $ControlBase's files, the reach probe, and
  # the test exe.
  $shaders = Join-Path $repairRoot 'src\games\twattila'
  Invoke-Fxc (Join-Path $shaders 'sss_soft_pcss.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'sss_soft_pcss.cso')
  Invoke-Fxc (Join-Path $shaders 'sss_soft.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'sss_soft.cso')
  Invoke-Fxc (Join-Path $PSScriptRoot 'basis.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'basis.cso') 'basis' $shaders
  $control = Join-Path $testBuild 'control_src'
  if (Test-Path -LiteralPath $control) { Remove-Item -LiteralPath $control -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $control | Out-Null
  foreach ($name in @('sss_soft_pcss.cs_5_0.hlsl', 'sss_soft.cs_5_0.hlsl', 'sss_soft.hlsli', 'sss_view.hlsli', 'sss.hlsli')) {
    $text = (& git -C $repairRoot show "${ControlBase}:src/games/twattila/$name") -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "git show ${ControlBase}:src/games/twattila/$name failed" }
    [IO.File]::WriteAllText((Join-Path $control $name), $text + "`n")
  }
  Invoke-Fxc (Join-Path $PSScriptRoot 'basis.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'basis_control.cso') 'basis' $control
  Invoke-Fxc (Join-Path $PSScriptRoot 'sss_soft_reach.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'sss_soft_reach.cso') 'reach' $shaders
  # The planted faults (tests.cpp FAULTS, the same order): one line of sss_soft.hlsli changed, found once.
  $faults = @(
    @('for (int search = 0; search < SSS_SOFT_SEARCH_TAPS; ++search)', 'for (int search = 1; search < SSS_SOFT_SEARCH_TAPS; ++search)'),
    @('SSS_SOFT_FILTER_DISK[filter], radius * receiver.unit', 'SSS_SOFT_FILTER_DISK[filter], 1.02f * radius * receiver.unit'),
    @('weight = seen ? smoothstep(1.f, 0.f, abs(dot(receiver.normal, surface) * receiver.plane.x + receiver.plane.y)) : 0.f;',
      'weight = smoothstep(1.f, 0.f, abs(dot(receiver.normal, surface) * receiver.plane.x + receiver.plane.y));'),
    @('return (weights > 0.f) ? sum / weights / receiver.unit : 0.f;', 'return (weights > 0.f) ? sum / weights / receiver.unit : 1.f;')
  )
  $faultFolder = Join-Path $testBuild 'fault_src'
  New-Item -ItemType Directory -Force -Path $faultFolder | Out-Null
  Copy-Item -Path (Join-Path $shaders 'sss*.hlsl*'), (Join-Path $shaders 'depth_normal.hlsli') -Destination $faultFolder -Force
  # Attila's form ends at the #else before the other add-ons' (they have lines of the same text).
  $whole = [IO.File]::ReadAllText($header) -replace "`r`n", "`n"
  $formEnd = $whole.IndexOf("`n#else`n")
  for ($index = 0; $index -lt $faults.Count; ++$index) {
    $from, $to = $faults[$index]
    $form = $whole.Substring(0, $formEnd)
    if (($form.Length - $form.Replace($from, '').Length) -ne $from.Length) { throw "fault $index`: its line is not in sss_soft.hlsli once" }
    [IO.File]::WriteAllText((Join-Path $faultFolder 'sss_soft.hlsli'), $form.Replace($from, $to) + $whole.Substring($formEnd))
    Invoke-Fxc (Join-Path $faultFolder 'sss_soft_pcss.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild "fault_$index.cso")
  }
  # --march: the dispatch list and the march with Find in both sizes (240 samples: *_short, 1920), each arm; the planted faults: the first
  # sample put back, the fade-out left out of the choice. The arms' names are tests.cpp's MARCH_ARMS.
  $march = [IO.File]::ReadAllText((Join-Path $shaders 'bend_sss_gpu.hlsli')) -replace "`r`n", "`n"
  $marchFaults = @{
    fault_first = @(@('[branch] if (inParameters.FindHit)', '[branch] if (inParameters.FindHit && state.hit < 0)'),
                    @('shadows.w ? index.w : shadows.z ? index.z : shadows.y ? index.y : shadows.x ? index.x : -1', 'shadows.x ? index.x : shadows.y ? index.y : shadows.z ? index.z : shadows.w ? index.w : -1'),
                    @('state.fade_out = fade_out;', 'state.fade_out = 0;'))
    fault_fade = @(, @('state.fade_out = fade_out;', 'state.fade_out = 0;'))
  }
  Invoke-Fxc (Join-Path $shaders 'sss_setup.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'march_setup.cso')
  foreach ($size in @(@('240', 'sss_bend_extended_find_short'), @('1920', 'sss_bend_extended_find'))) {
    Invoke-Fxc (Join-Path $shaders "$($size[1]).cs_5_0.hlsl") 'cs_5_0' (Join-Path $testBuild "march_first_$($size[0]).cso")
    Invoke-Fxc (Join-Path $shaders "$($size[1]).cs_5_0.hlsl") 'cs_5_0' (Join-Path $testBuild "march_last_$($size[0]).cso") -Defines 'BEND_SSS_FIND_LAST'
    Invoke-Fxc (Join-Path $shaders "$($size[1])_noskip.cs_5_0.hlsl") 'cs_5_0' (Join-Path $testBuild "march_last_noskip_$($size[0]).cso") -Defines 'BEND_SSS_FIND_LAST'
  }
  foreach ($name in $marchFaults.Keys) {
    $text = $march
    foreach ($pair in $marchFaults[$name]) {
      if (($text.Length - $text.Replace($pair[0], '').Length) -ne $pair[0].Length) { throw "$name`: '$($pair[0])' is not in bend_sss_gpu.hlsli once" }
      $text = $text.Replace($pair[0], $pair[1])
    }
    [IO.File]::WriteAllText((Join-Path $faultFolder 'bend_sss_gpu.hlsli'), $text)
    Invoke-Fxc (Join-Path $faultFolder 'sss_bend_extended_find_short.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild "march_${name}_240.cso") -Defines 'BEND_SSS_FIND_LAST'
  }
  "the probes: basis.cso, basis_control.cso (${ControlBase}'s files), sss_soft_reach.cso"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Push-Location -LiteralPath $testBuild
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /arch:AVX2 /clang:-ffp-contract=off /MT /DNOMINMAX /I $repairRoot "$PSScriptRoot\tests.cpp" /Fe:tests.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib
    if ($LASTEXITCODE -ne 0) { throw 'tests.cpp compile failed' }
  } finally {
    Pop-Location
  }
  "built: $testBuild\tests.exe"
  if ($DryRun) {
    "DRY RUN: tests.exe on the graphics card at 3840 x 2160: R1 (4 suns x 16 poses, two probes), 3 suns x 3 cameras x 4 scenes x 2 disks traced where a penumbra may lie (256 rays a pixel), 148 settings x 2 passes, the CPU's steps on ~180 k pixels a frame x 5 roundings, $($faults.Count) planted faults (~$ExpectedMinutes min, ~45 MB of crops)"
    return
  }
}

$exe = Join-Path $testBuild 'tests.exe'
$csos = @((Join-Path $testBuild 'sss_soft_pcss.cso'), (Join-Path $testBuild 'sss_soft.cso'), (Join-Path $testBuild 'basis.cso'),
          (Join-Path $testBuild 'basis_control.cso'), $header, (Join-Path $testBuild 'out'))
if ($Step -eq 'run' -or $Step -eq 'all') {
  $ErrorActionPreference = 'Continue'  # the exe's stderr lines are its own report, its exit code the verdict
  "tw_sss_pcss: expected $ExpectedMinutes min on the card, stopped after $LimitSeconds s"
  $record = Enter-CardTicket "tw_sss_pcss, expected $ExpectedMinutes min" 2 2 -NoLock:$NoLock
  try {
    Invoke-OnCard $exe $csos -Minutes ($LimitSeconds / 60) -NoLock | Tee-Object -Variable lines
    $code = $LASTEXITCODE
    [IO.File]::WriteAllLines((Join-Path $testBuild 'run.log'), [string[]]$lines)
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
  if ($code -ne 0) { throw "tw_sss_pcss failed (exit $code)" }
  "TW_SSS_PCSS: PASS, $(@($lines | Where-Object { $_ -match 'FAIL \(known\)' }).Count) known fails (tests.cpp KNOWN_FAILS, each at its number)"
}

if ($Step -eq 'march') {
  $ErrorActionPreference = 'Continue'
  $record = Enter-CardTicket "tw_sss_pcss --march, expected $ExpectedMinutes min" 2 2 -NoLock:$NoLock
  try {
    Invoke-OnCard $exe ($csos + '--march') -Minutes ($LimitSeconds / 60) -NoLock | Tee-Object -Variable lines
    $code = $LASTEXITCODE
    [IO.File]::WriteAllLines((Join-Path $testBuild 'march.log'), [string[]]$lines)
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
  if ($code -ne 0) { throw "tw_sss_pcss --march failed (exit $code)" }
}

if ($Step -eq 'time') {
  $ErrorActionPreference = 'Continue'
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  if ($DryRun) {
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_sss_pcss --time-dry' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 3
    try {
      $code = Invoke-Logged (Join-Path $testBuild 'time_dry.log') ($csos + '--time-dry')
    } finally {
      Exit-GpuLock -Record $record
    }
    if ($code -ne 0) { throw "tw_sss_pcss --time-dry failed (exit $code)" }
    return
  }
  # GPU timing runs alone.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_sss_pcss --time (GPU, 4K)' -Kind exclusive
  try {
    $code = Invoke-Logged (Join-Path $testBuild 'time.log') ($csos + '--time')
  } finally {
    Exit-GpuLock -Record $record
  }
  if ($code -ne 0) { throw "tw_sss_pcss --time failed (exit $code)" }
}
