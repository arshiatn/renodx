# The small forms of DLSS Frame Generation (tests.cpp). -Step build: the test and its planted faults, each in a mirror of the sources (the
# worktree is never written). -Step card: under one shared ticket of the maintainer's GPU lock, every arm, then each fault's arms: its rows
# must be red. Without -Step: both. -Dlls: a folder with NVIDIA's signed Streamline (sl.*.dll) and nvngx_dlssg.dll. -Out: the build folder.
param([ValidateSet('', 'build', 'card')][string]$Step = '', [Parameter(Mandatory)][string]$Out, [string]$Dlls = '')
$ErrorActionPreference = 'Stop'
$env:RENODX_TW_TEST_NO_NEWER_MODELS = '1'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$generation = 'src\games\twattila\dlaa_helper\fg_d3d12.hpp'
# Each fault: the text it changes, the text in its place, the arms it runs, the rows that must be red.
$plants = [ordered]@{
  auto_as_on = @('mode = sl::DLSSGMode::eAuto;', 'mode = sl::DLSSGMode::eOn;', 'auto', 'T1a')
  auto_for_2x = @('auto_ = shared->fg_multiplier == 1 &&', 'auto_ = shared->fg_multiplier <= 2 &&', 'auto', 'T1e')
  no_bit = @('(auto_ ? 1u << 17 : 0u)', '0u', 'auto', 'T1c')
  asked_late = @("if (preset != 0) {`n        const auto asked_at", "if (false) {`n        const auto asked_at", '3', 'T3b')
  zero_ahead = @("if (preset != 0) {`n        const auto asked_at", "if (true) {`n        const auto asked_at", '0', 'T3a')
  no_limit = @('WaitForResult(std::chrono::seconds(1))', 'WaitForResult(std::chrono::seconds(10))', 'slow', 'T3d')
  success_told = @('if (FAILED(error.hres)) {', 'if (true) {', '0', 'T4c')
  same_word = @('if (applied_ui_ && running_preset_ != 1u && running_preset_ != 3u) {', 'if (applied_ui_) {', '1', 'T2b')
  each_frame = @('std::exchange(estimated_, {chain_width_, chain_height_}) != std::array{chain_width_, chain_height_}', 'true', '2', 'T5')
}
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
if ($Step -in '', 'build') {
  if ($Dlls -eq '') { throw '-Dlls is needed to build' }
  Get-ChildItem -LiteralPath $Dlls -File | Where-Object { $_.Name -like 'sl.*.dll' -or $_.Name -eq 'nvngx_dlssg.dll' } | Copy-Item -Destination $Out -Force
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $Out
  $helper = Join-Path $repoRoot 'src\games\twattila\dlaa_helper'
  # The passes the class holds and names, as the helper's build.ps1 makes them.
  & "$repoRoot\bin\dxc.exe" -nologo -T cs_6_0 -E main -O3 -Fh "$Out\rr_psr.h" -Vn RR_PSR "$helper\rr_psr.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'rr_psr.hlsl failed' }
  & "$repoRoot\bin\dxc.exe" -nologo -T cs_6_0 -E main -O3 -D RR_LAST_GUIDES_ROOT -Fh "$Out\rr_last_guides.h" -Vn RR_LAST_GUIDES "$helper\..\aa_rr_guides_last.cs_5_0.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'aa_rr_guides_last.cs_5_0.hlsl failed' }
  & "$repoRoot\bin\dxc.exe" -nologo -T cs_6_0 -E main -O3 -Fh "$Out\fg_ui.h" -Vn FG_UI "$helper\fg_ui.cs_6_0.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'fg_ui.cs_6_0.hlsl failed' }
  & "$repoRoot\bin\dxc.exe" -nologo -T cs_6_0 -E main -O3 -D MOTION_XY_ROOT -Fh "$Out\motion_xy.h" -Vn MOTION_XY "$helper\motion_xy.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'motion_xy.hlsl failed' }
  & "$repoRoot\bin\fxc.exe" /nologo /T cs_5_0 /E main /O3 /Fh "$Out\motion_xy_11.h" /Vn MOTION_XY_11 "$helper\motion_xy.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'motion_xy.hlsl failed (fxc)' }
  $includes = 'external\reshade', 'external\frozen\include', 'external\gtl\include', 'external\Detours\include' | ForEach-Object { "/I$repoRoot\$_" }
  $includes += 'external\DLSS\include', 'external\Streamline\include' | ForEach-Object { "-imsvc$repoRoot\$_" }
  foreach ($name in @('plain') + @($plants.Keys)) {
    $root = $repoRoot
    if ($name -ne 'plain') {
      $root = Join-Path $Out 'mirror'
      foreach ($folder in 'games\twattila', 'games\talesofarise_dlss', 'utils') {
        & robocopy (Join-Path $repoRoot "src\$folder") (Join-Path $root "src\$folder") *.h *.hpp /S /PURGE /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
      }
      $from, $to, $null, $null = $plants[$name]
      $text = [IO.File]::ReadAllText((Join-Path $repoRoot $generation)).Replace("`r`n", "`n")
      if ([regex]::Matches($text, [regex]::Escape($from)).Count -ne 1) { throw "the planted fault $name does not find its text once" }
      [IO.File]::WriteAllText((Join-Path $root $generation), $text.Replace($from, $to))
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "/I$root" @includes "/I$Out" "$PSScriptRoot\tests.cpp" "/Fo$name.obj" "/Fe:$name.exe" /link /OPT:REF /OPT:ICF `
      "$repoRoot\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib" d3d11.lib d3d12.lib dxgi.lib user32.lib advapi32.lib shell32.lib version.lib wintrust.lib crypt32.lib
    if ($LASTEXITCODE -ne 0) { throw "FG small forms test compile failed: $name" }
  }
  'BUILD OK'
}
if ($Step -in '', 'card') {
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  $record = $null
  $wrong = @()
  try {
    if (Test-Path -LiteralPath $lockModule) {
      Import-Module $lockModule -Force
      $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_fg_small_forms, about 3 min' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 2 2>$null
    }
    & (Join-Path $Out 'plain.exe')
    if ($LASTEXITCODE -ne 0) { throw "FG small forms test: exit $LASTEXITCODE (1 failed, 2 not run)" }
    foreach ($name in $plants.Keys) {
      $null, $null, $arms, $row = $plants[$name]
      $lines = @(& (Join-Path $Out "$name.exe") $arms)
      $caught = $LASTEXITCODE -eq 1 -and @($lines -match "^FAIL $row ").Count -eq 1
      "fault ${name}: $(if ($caught) { 'red, as it must' } else { "NOT as it must (row $row)" }): $(@($lines -match '^(FAIL|NOT RUN)') -join '; ')"
      if (-not $caught) { $wrong += $name }
    }
  } finally {
    if ($record) { Exit-GpuLock -Record $record 2>$null | Out-Null }
  }
  if ($wrong.Count -ne 0) { throw "FG small forms test failed: $($wrong -join ', ')" }
  "FG small forms: PASS ($($plants.Count) planted faults caught)"
}
exit 0  # not the last fault's 1
