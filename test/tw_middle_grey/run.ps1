# The scene's middle grey (tests.cpp, middle_grey.hpp) on the graphics card, under a shared ticket of tools\tw's GPU lock, and
# copies of the header with one fault each, which must fail. amd64. -Out: the test program's folder. -Step build (inside
# build_lock), then -Step run; without it both. A program that says nothing new for -QuietS seconds is stopped (its time as a whole
# is the card's other jobs': each frame waits for the card, 20 s were too few for the ten cases on 12-24).
param([string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [double]$QuietS = 60)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_middle_grey') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
# One fault each: name, text (must be there exactly once), replacement.
$faults = @(
  @('good', '', ''),
  @('white_alone', '(black_white[1] - black_white[0])', 'black_white[1]'),
  @('one_for_018', '0.18f * (black_white', '1.f * (black_white'),
  @('black_left_out', 'const float grey = black_white[0] + (', 'const float grey = 0.f + ('),
  @('channels_swapped', '(black_white[1] - black_white[0])', '(black_white[0] - black_white[1])'),
  @('two_frames_late', 'std::array<Slot, 3> slots_;', 'std::array<Slot, 2> slots_;'),
  @('no_light_let_through', 'if (std::isfinite(grey) && grey > 0.f && black_white[1] > black_white[0]) {', 'if (grey != 0.f) {'),
  @('old_grey_kept', '      grey_ = 0.f;', '      grey_ += 0.f;'),
  @('not_forgotten', '      *this = {};', ''),
  @('half_as_whole', "          case DXGI_FORMAT_R16G16_FLOAT:`n          case DXGI_FORMAT_R16G16B16A16_FLOAT: {", "          case DXGI_FORMAT_D16_UNORM: {")
)
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  $header = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\middle_grey.hpp')).Replace("`r`n", "`n")
  foreach ($fault in $faults) {
    $text = $header
    if ($fault[1] -ne '') {
      if ($header.Split(@($fault[1]), [StringSplitOptions]::None).Count -ne 2) { throw "fault $($fault[0]): its text is not there exactly once" }
      $text = $header.Replace($fault[1], $fault[2])
    }
    $folder = Join-Path $Out $fault[0]
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    [IO.File]::WriteAllText("$folder\middle_grey.hpp", $text)
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "/I$folder" (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$folder\tests.obj" "/Fe:$folder\middle_grey.exe" /link d3d11.lib dxgi.lib dxguid.lib | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "middle grey test compile failed ($($fault[0]))" }
  }
}
if ($Step -eq 'build') { return }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = $null
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_middle_grey (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
$missed = @()
try {
  foreach ($fault in $faults) {
    $folder = Join-Path $Out $fault[0]
    $test = Start-Process -FilePath "$folder\middle_grey.exe" -NoNewWindow -PassThru -RedirectStandardOutput "$folder\last_run.txt"
    $null = $test.Handle
    $said = 0
    $quiet = [Diagnostics.Stopwatch]::StartNew()
    while (-not $test.WaitForExit([int][math]::Min(500, $QuietS * 1000))) {
      $lines = @(Get-Content -LiteralPath "$folder\last_run.txt").Count
      if ($lines -ne $said) {
        $said = $lines
        $quiet.Restart()
      } elseif ($quiet.Elapsed.TotalSeconds -ge $QuietS) {
        Stop-CardProgram $test
        throw "middle grey test ($($fault[0])) stopped: nothing new for $QuietS s after $said lines"
      }
    }
    $failed = @(Get-Content -LiteralPath "$folder\last_run.txt" | Where-Object { $_ -like 'FAIL *' })
    if ($fault[0] -eq 'good') {
      Get-Content -LiteralPath "$folder\last_run.txt"
      if ($test.ExitCode -ne 0) { throw 'middle grey test failed' }
    } elseif ($test.ExitCode -eq 1 -and $failed.Count -gt 0) {
      "fault $($fault[0]): caught by $($failed.Count) case(s), first: $($failed[0].Substring(6))"
    } else {
      $missed += $fault[0]
      "fault $($fault[0]): NOT CAUGHT (exit $($test.ExitCode))"
    }
  }
} finally {
  Exit-GpuLock -Record $record
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($missed.Count -gt 0) { throw "faults not caught: $($missed -join ', ')" }
'Middle grey test passed; every fault caught.'
