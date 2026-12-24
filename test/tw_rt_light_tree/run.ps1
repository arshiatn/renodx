# NVIDIA's light tree over the frame's torches (tests.cpp, R-2574): the cut, its refit on the card, the walks, the chances, what comes
# since the cut; every planted fault must be caught. amd64, on the graphics card under a shared ticket of tools/tw's GPU lock.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the test programs' folder. -Lists: a folder with kept lists of the game (map.twll,
# take_0.twll to take_7.twll, dlaa_bridge.h RtLight behind 16 bytes); without it a made town alone.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card; without it both.
param([string]$Bin = '', [string]$Out = '', [string]$Lists = '-', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repository = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repository 'bin' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_light_tree') (Split-Path -Leaf $repository) }
# Faults in rt_light_tree.hpp, each a program of its own, which must end red: a line, what stands there instead, and what the red line says.
$faults = [ordered]@{
  # The last list's numbers stay: leaves stand for other torches than they were cut for. Those past a shorter list name nobody, so the
  # program ends red and not with a write outside its memory.
  map_once = @('    follow(&now_of_making_);', '    std::ranges::replace_if(now_of_making_, [&](uint32_t number) { return number >= torches.size(); }, NO_MATCHING_LIGHT);', '\[map:')
  came_lost = @('        tree_->SetNewcomers(newcomers);', '        tree_->SetNewcomers({});', '\[coverage')
  new_root_stays = @('    add(LIGHT_TREE_NEW_ROOT);', '    if (new_links_[0] != LIGHT_TREE_LEAF + torches_) add(LIGHT_TREE_NEW_ROOT);', '\[coverage')
  never_again = @('    if (!cut_.valid() && !torches.empty() && (torches != cut_from_ || !tree_ || now_of_used_.size() != tree_->Torches())) {', '    if (!cut_.valid() && !torches.empty() && torches != cut_from_) {', 'another list for one frame')
}
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  $helper = Join-Path $repository 'src\games\twattila\dlaa_helper'
  # RENODX_RECORDER: the tree's upkeep counts its cuts.
  $common = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DRENODX_RECORDER', "/I$helper", (Join-Path $PSScriptRoot 'tests.cpp'))
  $libraries = @('/link', 'd3d12.lib', 'dxgi.lib', 'dxguid.lib')
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /Fe:rt_light_tree.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'light tree test compile failed' }
  $text = [IO.File]::ReadAllText((Join-Path $helper 'rt_light_tree.hpp')).Replace("`r", '')
  foreach ($name in $faults.Keys) {
    $from, $to = $faults[$name][0, 1]
    if (($text.Split([string[]]@($from), 'None').Count) -ne 2) { throw "fault $name`: its line is not there once" }
    [IO.File]::WriteAllText((Join-Path $Out "$name.hpp"), $text.Replace($from, $to))
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common "/DLIGHT_TREE_HPP=\`"$($Out.Replace('\', '/'))/$name.hpp\`"" "/Fe:$name.exe" "/Fo:$name.obj" @libraries
    if ($LASTEXITCODE -ne 0) { throw "fault $name`: compile failed" }
  }
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard -Exe (Join-Path $Out 'rt_light_tree.exe') -Arguments @($repository, $Bin, $Out, $Lists) -Minutes 6 -VramGb 1 -RamGb 2
$failed = $LASTEXITCODE -ne 0
foreach ($name in $faults.Keys) {
  $said = Invoke-OnCard -Exe (Join-Path $Out "$name.exe") -Arguments @($repository, $Bin, $Out, '-', 'faulty') -Minutes 2 -VramGb 1 -RamGb 1
  $caught = $LASTEXITCODE -eq 1 -and @($said -match "^FAIL A .*$($faults[$name][2])").Count -ne 0
  "$(if ($caught) { 'ok  ' } else { 'FAIL' }) A fault $name`: $(($said -match '^FAIL') -join ' | ')"
  $failed = $failed -or -not $caught
}
if ($failed) { throw 'light tree test failed' }
'ALL OK, the faults in the cut too'
