# The objects' motion at the rays' trace in Tales of Arise and Expeditions: Rome (tests.cpp; talesofarise_dlss/trace_motion.hpp,
# R-2721) on the graphics card. Needs a built talesofarise add-on: -Include, the folder with its shader headers (default
# build\talesofarise.include). -Mutants: a fault each planted in a copy of the header in -OutDir (the worktree is never
# written); each must fail with a FAIL line naming its Kills bar. -OutDir: where the exes go. The runs hold a shared ticket of
# tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it. RENODX_TW_TEST_STEP=build: built, not run;
# then -SkipBuild with the same arguments: run, not built.
param([string]$Include = '', [string]$OutDir = '', [switch]$Mutants, [switch]$SkipBuild, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $root 'build\talesofarise.include' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ue_velocity_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$headers = Join-Path $root 'src\games\talesofarise_dlss'
$runs = @(@{ Name = 'test' })
if ($Mutants) {
  $runs += @(
    @{ Name = 'M1'; Kills = 'V4'; Old = "  cleared.swap(internal::state.cleared);`n"; New = '' },
    @{ Name = 'M2'; Kills = 'V2'; Old = '-jitter[1] *'; New = 'jitter[1] *' },
    @{ Name = 'M3'; Kills = 'V2'; Old = '{state.depth.Get(), velocity_view.Get()}'; New = '{state.depth.Get(), nullptr}' },
    @{ Name = 'M4'; Kills = 'V5'; Old = ' && previous_camera == state.camera;'; New = ';' },
    @{ Name = 'M5'; Kills = 'V7'; Old = 'of_the_scene) != 1)'; New = 'of_the_scene) == 0)' },
    @{ Name = 'M6'; Kills = 'V8'; Old = 'state.noted_frame + 1 == state.frame && '; New = '' },
    @{ Name = 'M7'; Kills = 'V10'; Old = 'previous_camera == state.camera;'; New = '!(previous_camera == camera);' }
  )
}
if (-not $SkipBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $build
  foreach ($run in $runs) {
    # The header first in the include path: the worktree's, or the copy with the fault (its own includes come from the worktree's).
    $first = $headers
    if ($run.Kills) {
      $first = Join-Path $build $run.Name
      New-Item -ItemType Directory -Force -Path $first | Out-Null
      $text = [IO.File]::ReadAllText((Join-Path $headers 'trace_motion.hpp')).Replace("`r`n", "`n")
      $found = ([regex]::Matches($text, [regex]::Escape($run.Old))).Count
      if ($found -ne 1) { throw "mutant $($run.Name): its text found $found times" }
      [IO.File]::WriteAllText((Join-Path $first 'trace_motion.hpp'), $text.Replace($run.Old, $run.New))
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $first /I $headers /I $root /I $Include /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:ue_velocity_$($run.Name).exe" "/Fo:ue_velocity_$($run.Name).obj" /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib
    if ($LASTEXITCODE -ne 0) { throw "UE velocity $($run.Name) compile failed" }
  }
}
$failed = $false
foreach ($run in $runs) {
  $output = @(Invoke-OnCard -Exe (Join-Path $build "ue_velocity_$($run.Name).exe") -Arguments @($root) -Minutes 1 -VramGb 1 -RamGb 1 -NoLock:$NoLock)
  $output | Out-Host
  if ($env:RENODX_TW_TEST_STEP -eq 'build') { continue }
  if (-not $run.Kills) {
    if ($LASTEXITCODE -ne 0 -or -not ($output -match '^UE VELOCITY PASS')) { $failed = $true }
  } elseif ($LASTEXITCODE -ne 0 -and ($output -match "^FAIL $($run.Kills) ")) {
    Write-Host "MUTANT $($run.Name) KILLED by $($run.Kills)"
  } else {
    Write-Host "MUTANT $($run.Name) SURVIVED (meant for $($run.Kills))"
    $failed = $true
  }
}
if ($failed) { throw 'UE velocity tests failed' }
if ($env:RENODX_TW_TEST_STEP -ne 'build') { Write-Host "UE VELOCITY TESTS PASS ($($runs.Count - 1) faults killed)" }
