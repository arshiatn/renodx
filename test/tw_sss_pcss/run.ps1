# Softer Away from the Caster in Fernando 2005's whole form (tests.cpp: the bars there) on WARP at 3840 x 2160.
# -Step build (through tools\tw\lab\build_lock.py): the disks as poisson_disks.py makes them (B1's text), byte gate H
# (tw_motion_guard's: every add-on shader whose includes reach an HLSL file changed since $GateBase compiles to the same
# bytes from this tree and from $GateBase's files; none is meant to change; sss_soft_pcss.cs_5_0.hlsl is new: it must compile),
# the two passes' csos with the build's fxc flags and the test exe (clang-cl, amd64) in tools\tw\testbin\tw_sss_pcss (the
# maintainer's excluded folder). -Step run (outside the build lock; WARP, no GPU lock): the exe, its log run.log there.
# -Step all: both. -DryRun: the build step, then the plan, no run.
# -Step time (the quiet window's job, after -Step build; no agent beside it): both passes' GPU time on the hardware GPU at
# 4K (tests.exe --time, no bar: the cost reported) under an exclusive ticket of tools\tw's GPU lock, log time.log there.
# -Step time -DryRun: tests.exe --time-dry on WARP (no lock, numbers meaningless), log time_dry.log.
param([ValidateSet('build', 'run', 'all', 'time')][string]$Step = 'all', [string]$GateBase = '51e0417d7', [switch]$DryRun)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sss_pcss'
$header = Join-Path $repairRoot 'src\games\twattila\sss_soft.hlsli'
$fxc = Join-Path $repairRoot 'bin\fxc.exe'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

# CMakeLists.txt's fxc flags (/D __SHADER_TARGET_MAJOR / MINOR, /DNDEBUG, /Gec below 5_1); its warnings on stderr are no error.
function Invoke-Fxc([string]$Source, [string]$Target, [string]$Out) {
  $major, $minor = $Target.Substring(3, 1), $Target.Substring(5, 1)
  $flags = @('/D', "__SHADER_TARGET_MAJOR=$major", '/D', "__SHADER_TARGET_MINOR=$minor", '/DNDEBUG')
  if ([int]$major -lt 5 -or $minor -eq '0') { $flags += '/Gec' }
  $ErrorActionPreference = 'Continue'
  $output = & $fxc $Source -T $Target @flags /nologo /O3 /Qstrip_reflect -E main -Fo $Out 2>&1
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
  foreach ($path in @(& git -C $repairRoot diff --name-only $GateBase -- src | Where-Object { $_ -match '\.hlsli?$' })) {
    $changed[[IO.Path]::GetFullPath((Join-Path $repairRoot $path))] = $path
  }
  $added = @((@(& git -C $repairRoot diff --name-only --diff-filter=A $GateBase -- src) +
              @(& git -C $repairRoot ls-files --others --exclude-standard -- src)) | Where-Object { $_ -match '\.hlsli?$' })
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
  New-Item -ItemType Directory -Force -Path $gateOut | Out-Null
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
  if ($differ.Count -or -not $old) { throw "byte gate H FAIL: $($differ.Count) of $old shaders differ from ${GateBase}'s" }
  "PASS byte gate H (B7): $old shaders byte-equal to ${GateBase}'s, $(@($units | Where-Object { $_.New }).Count) new; changed: $(@($changed.Values) -join ', ')"

  # The two passes as the add-on embeds them, and the test exe.
  Invoke-Fxc (Join-Path $repairRoot 'src\games\twattila\sss_soft_pcss.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'sss_soft_pcss.cso')
  Invoke-Fxc (Join-Path $repairRoot 'src\games\twattila\sss_soft.cs_5_0.hlsl') 'cs_5_0' (Join-Path $testBuild 'sss_soft.cso')
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Push-Location -LiteralPath $testBuild
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot "$PSScriptRoot\tests.cpp" /Fe:tests.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib
    if ($LASTEXITCODE -ne 0) { throw 'tests.cpp compile failed' }
  } finally {
    Pop-Location
  }
  "built: $testBuild\tests.exe"
  if ($DryRun) {
    "DRY RUN: tests.exe on WARP at 3840 x 2160: 4 scenes x 2 suns traced (256 rays a pixel), 16 settings x 2 passes + 1 repeat dispatch (~5-15 CPU min, ~1 GB RAM, ~15 MB of crops)"
    return
  }
}

$exe = Join-Path $testBuild 'tests.exe'
$csos = @((Join-Path $testBuild 'sss_soft_pcss.cso'), (Join-Path $testBuild 'sss_soft.cso'), $header, (Join-Path $testBuild 'out'))
if ($Step -eq 'run' -or $Step -eq 'all') {
  $ErrorActionPreference = 'Continue'  # the exe's stderr lines are its own report, its exit code the verdict
  $callerWarp = $env:RENODX_TW_TEST_WARP
  $env:RENODX_TW_TEST_WARP = '1'
  try {
    $code = Invoke-Logged (Join-Path $testBuild 'run.log') $csos
  } finally {
    $env:RENODX_TW_TEST_WARP = $callerWarp
  }
  if ($code -ne 0) { throw "tw_sss_pcss failed (exit $code)" }
  'TW_SSS_PCSS: every bar PASS'
}

if ($Step -eq 'time') {
  $ErrorActionPreference = 'Continue'
  if ($DryRun) {
    $code = Invoke-Logged (Join-Path $testBuild 'time_dry.log') ($csos + '--time-dry')
    if ($code -ne 0) { throw "tw_sss_pcss --time-dry failed (exit $code)" }
    return
  }
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  # GPU timing runs alone.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_sss_pcss --time (GPU, 4K)' -Kind exclusive
  try {
    $code = Invoke-Logged (Join-Path $testBuild 'time.log') ($csos + '--time')
  } finally {
    Exit-GpuLock -Record $record
  }
  if ($code -ne 0) { throw "tw_sss_pcss --time failed (exit $code)" }
}
