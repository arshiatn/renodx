# twattila/rt_core.hpp's kept Light Bounce (tests.cpp: R-052, d_r052_1207 and its fix round r052c_1207): the static bars
# (B7, the helper's PATH_KEEP_LIGHT pinned to dlaa_bridge.h's PATH_KEEP_LIGHT_FRAMES), then the test on the GPU at 4K
# under a SHARED ticket of tools\tw's GPU lock (-Warp: WARP, no ticket). -Mutants: each mutant applied to a copy of src
# in the test folder (the worktree is never written), its static bars and its test run; every one must fail.
# Needs a twattila build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include
# (the x64 build's; the x86 test takes the same byte arrays). Test programs only in the maintainer's excluded folder.
# -DebugLayer: the D3D11 debug layer (its corruptions, errors and warnings fail the run). Every run fails on a display
# driver event in the System log (nvlddmkm, Display 4101) while its test program ran, which the program cannot see.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Include = '', [switch]$Warp, [switch]$Mutants,
      [switch]$DebugLayer, [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_kept_$Architecture" }
$testRoot = Join-Path $repairRoot 'test\tw_bounce_kept'
$external = Join-Path $repairRoot 'external'

# B7: the static bars over a source root (the worktree, or a mutant's copy). Returns the failed bars' lines.
function Test-StaticBars([string]$Root) {
  $games = Join-Path $Root 'src\games'
  $code = { param($file) @(Get-Content -LiteralPath $file | Where-Object { $_ -notmatch '^\s*//' }) }
  $count = { param($lines, $pattern) @($lines | Where-Object { $_ -match $pattern }).Count }
  $failed = @()
  $headers = @(Get-ChildItem -Path (Join-Path $games 'twattila'), (Join-Path $games 'rysesonofrome'), (Join-Path $games 'twshogun2completeedition') -Filter *.hpp)
  $old = ($headers | ForEach-Object { & $count (& $code $_.FullName) 'bounced_frame \+ 1' } | Measure-Object -Sum).Sum
  if ($old -ne 0) { $failed += "B7 'bounced_frame + 1' lines: $old (want 0)" }
  $core = & $code (Join-Path $games 'twattila\rt_core.hpp')
  if ((& $count $core 'applied_bounce_frame \+ 1 >=') -ne 1) { $failed += "B7 'applied_bounce_frame + 1 >=' lines: want 1" }
  $lately = & $count $core 'RaysBounceLately\(\)'
  if ($lately -ne 3) { $failed += "B7 'RaysBounceLately()' lines: $lately (want 3: its definition, PathsReplaceAmbientNow, Trace)" }
  foreach ($file in 'twattila\light_bounce.hpp', 'rysesonofrome\light_bounce.hpp') {
    $lines = & $code (Join-Path $games $file)
    $field = & $count $lines 'bool traced_rays = false;'
    $reset = & $count $lines '^\s*objects\.traced_rays = false;'
    $argument = & $count $lines 'objects\.traced_rays\);'
    $assignment = & $count $lines '^\s*objects\.traced_rays = rays;'
    if (@($field, $reset, $argument, $assignment | Where-Object { $_ -ne 1 }).Count -ne 0 -or (& $count $lines 'traced_rays') -ne 4) {
      $failed += "B7 $file traced_rays: field $field, reset $reset, argument $argument, assignment $assignment (want 1 each, 4 lines)"
    }
  }
  if ((& $count (& $code (Join-Path $games 'twattila\rt_scene.hpp')) 'if \(!internal::PathsReplaceAmbientNow\(\)\) return \{\};') -ne 1) {
    $failed += "B7 OnPathAmbientDraw's PathsReplaceAmbientNow(): want 1"
  }
  # SHOULD 2: the add-on's keep ends within the helper's learned-light keep, one value (dlaa_bridge.h) for both.
  $bridge = Get-Content -LiteralPath (Join-Path $games 'twattila\dlaa_bridge.h') -Raw
  $match = [regex]::Match($bridge, 'constexpr uint32_t PATH_KEEP_LIGHT_FRAMES = (\d+);')
  $helper = & $code (Join-Path $games 'twattila\dlaa_helper\rt_d3d12.hpp')
  $keeps = @($helper | ForEach-Object { [regex]::Matches($_, 'path_ambient_frame_ \+ (\d+) >= frame') } | ForEach-Object { $_.Groups[1].Value })
  if (-not $match.Success -or $keeps.Count -ne 2 -or @($keeps | Where-Object { $_ -ne $match.Groups[1].Value }).Count -ne 0) {
    $failed += "helper pin: PATH_KEEP_LIGHT_FRAMES $($match.Groups[1].Value), the helper's keeps: $($keeps -join ', ') (want 2, each that value)"
  }
  return $failed
}

$static = @(Test-StaticBars $repairRoot)
if ($static.Count -ne 0) { $static | ForEach-Object { Write-Host "FAIL $_" }; throw 'Bounce kept static bars failed' }
Write-Host 'B7 static bars and the helper pin: ok'

$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
function Build-Test([string]$Root, [string]$Exe) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 `
    -Wno-deprecated-declarations /I $Root /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" "/Fe:$Exe" /link /OPT:REF /OPT:ICF `
    "$external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib | Out-Host
  return $LASTEXITCODE
}

# The mutants (r052c_1207 fix round, part 4.4): file, the text replaced (exactly once), its replacement, the bar meant to kill it.
$mutantList = @(
  @{ Name = 'M1'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2'
     Old = 'return runtime.settings.path_ambient && runtime.path_ambient_on && RaysBounceLately();'
     New = 'return runtime.settings.path_ambient && runtime.path_ambient_on && runtime.bounced_frame != UINT64_MAX && runtime.bounced_frame + 1 >= runtime.frame;' },
  @{ Name = 'M2'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2 B3 B4'
     Old = "    if (runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES) {`n      runtime.applied_bounce_frame = runtime.frame;`n    }"
     New = "    if (runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES) {`n    }" },
  @{ Name = 'M3'; File = 'twattila\rt_core.hpp'; Kills = 'B2'; Old = '!traced_kept || !replacing ||'; New = '!traced_kept ||' },
  @{ Name = 'M4'; File = 'twattila\rt_core.hpp'; Kills = 'B2'; Old = '!traced_kept || !replacing ||'; New = '!replacing ||' },
  @{ Name = 'M5'; File = 'twattila\rt_core.hpp'; Kills = 'B2 B4'
     Old = 'if (runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES) {'; New = 'if (true) {' },
  @{ Name = 'M6'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2 B4'
     Old = 'runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES'; New = 'runtime.frame - runtime.bounced_frame < PATHS_KEPT_FRAMES' },
  @{ Name = 'M7'; File = 'twattila\rt_core.hpp'; Kills = 'B2 B3'; Old = '!traced_kept || !replacing ||'; New = '!traced_kept || !PathsReplaceAmbientNow() ||' },
  @{ Name = 'M8'; File = 'twattila\rt_core.hpp'; Kills = 'B7'
     Old = '&& runtime.settings.path_tracing && RaysBounceLately();'; New = '&& runtime.settings.path_tracing && runtime.bounced_frame + 1 == runtime.frame;' },
  @{ Name = 'M9'; File = 'twattila\rt_core.hpp'; Kills = 'B8'
     Old = "  runtime.applied_bounce_frame = runtime.frame;`n  PublishAmbientReplaced();"; New = '  runtime.applied_bounce_frame = runtime.frame;' },
  @{ Name = 'M10'; File = 'twattila\light_bounce.hpp'; Kills = 'part 2, B7'
     Old = "  objects.traced_rays = false;`n  objects.light_desc = light_desc;"; New = '  objects.light_desc = light_desc;' },
  @{ Name = 'M11'; File = 'twattila\rt_core.hpp'; Kills = 'B9'
     Old = "      runtime.applied_bounce_frame = runtime.frame;`n    }"; New = "      runtime.applied_bounce_frame = runtime.frame;`n      runtime.bounced_frame = runtime.frame;`n    }" },
  @{ Name = 'M12'; File = 'twattila\rt_core.hpp'; Kills = 'B2 B3'; Old = ' || runtime.bounce_size != std::array{width, height}'; New = '' },
  @{ Name = 'M13'; File = 'twattila\rt_core.hpp'; Kills = 'B2 B3'; Old = ' || runtime.bounce_scale != scale) {'; New = ') {' },
  @{ Name = 'M14'; File = 'twattila\light_bounce.hpp'; Kills = 'part 2'; Old = 'objects.traced_rays = rays;'; New = 'objects.traced_rays = true;' },
  @{ Name = 'M15'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2 B10'
     Old = 'return runtime.applied_bounce_frame != UINT64_MAX && runtime.applied_bounce_frame + 1 >= runtime.frame;'
     New = 'return runtime.bounced_frame != UINT64_MAX && runtime.bounced_frame + 1 >= runtime.frame;' }
)

$runs = @(@{ Name = 'test'; Exe = (Join-Path $OutDir 'bounce_kept.exe'); Static = @() })
if ((Build-Test $repairRoot $runs[0].Exe) -ne 0) { throw 'Bounce kept test compile failed' }
if ($Mutants) {
  $copy = Join-Path $OutDir 'mutant_root'
  if (Test-Path -LiteralPath $copy) { Remove-Item -LiteralPath $copy -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $copy | Out-Null
  Copy-Item -LiteralPath (Join-Path $repairRoot 'src') -Destination $copy -Recurse
  foreach ($mutant in $mutantList) {
    $file = Join-Path $copy "src\games\$($mutant.File)"
    $original = [IO.File]::ReadAllText($file)
    $text = $original.Replace("`r`n", "`n")
    $found = ([regex]::Matches($text, [regex]::Escape($mutant.Old))).Count
    if ($found -ne 1) { throw "mutant $($mutant.Name): its text found $found times in $($mutant.File)" }
    [IO.File]::WriteAllText($file, $text.Replace($mutant.Old, $mutant.New))
    try {
      $exe = Join-Path $OutDir "bounce_kept_$($mutant.Name).exe"
      $static = @(Test-StaticBars $copy)
      $built = Build-Test $copy $exe
      $runs += @{ Name = $mutant.Name; Exe = $(if ($built -eq 0) { $exe } else { '' }); Static = $static; Kills = $mutant.Kills }
    } finally {
      [IO.File]::WriteAllText($file, $original)
    }
  }
}

if (-not $Warp) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_bounce_kept tests ($Architecture)" -Kind shared -NeedVramGb 3 -NeedRamGb 3
} else {
  $env:RENODX_TW_TEST_WARP = '1'
}
if ($DebugLayer) { $env:RENODX_TW_TEST_DEBUG = '1' }
$failed = $false
try {
  foreach ($run in $runs) {
    Write-Host "== $($run.Name)"
    $code = 1
    if ($run.Exe) {
      $started = Get-Date
      & $run.Exe | Out-Host
      $code = $LASTEXITCODE
      Start-Sleep -Seconds 2  # the driver's event written after the program ended
      $driver = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; StartTime = $started.AddSeconds(-1) } -ErrorAction SilentlyContinue |
                  Where-Object { $_.ProviderName -eq 'nvlddmkm' -or ($_.ProviderName -eq 'Display' -and $_.Id -eq 4101) })
      $driver | ForEach-Object { Write-Host "FAIL display driver event $($_.ProviderName) $($_.Id) at $($_.TimeCreated.ToString('HH:mm:ss.fff')): $(($_.Properties | ForEach-Object { $_.Value }) -join ' | ')" }
      if ($driver.Count -ne 0) { $code = 1; if ($run.Name -ne 'test') { $failed = $true } }
    } else {
      Write-Host 'did not build'
    }
    $run.Static | ForEach-Object { Write-Host "FAIL $_" }
    if ($run.Name -eq 'test') {
      if ($code -ne 0) { $failed = $true }
    } elseif ($code -eq 0 -and $run.Static.Count -eq 0) {
      Write-Host "MUTANT $($run.Name) SURVIVED (meant for $($run.Kills))"
      $failed = $true
    } else {
      Write-Host "MUTANT $($run.Name) KILLED (exit $code, static bars failed $($run.Static.Count); meant for $($run.Kills))"
    }
  }
} finally {
  Remove-Item Env:\RENODX_TW_TEST_DEBUG -ErrorAction SilentlyContinue
  if ($Warp) { Remove-Item Env:\RENODX_TW_TEST_WARP -ErrorAction SilentlyContinue } else { Exit-GpuLock -Record $record }
}
if ($failed) { throw 'Bounce kept tests failed' }
Write-Host "BOUNCE KEPT $Architecture PASS$(if ($Mutants) { ", $($runs.Count - 1) mutants killed" })"
