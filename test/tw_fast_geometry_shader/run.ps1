# NVIDIA's fast geometry shader on the player's PC (tests.cpp: the bars), through twattila\fast_geometry_shader.hpp on the graphics card. Needs the
# game's shader dump (bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso, not in the repository). The exes in tools\tw\testbin\tw_fast_geometry_shader\<worktree>
# (the maintainer's excluded folder; the mark's file lies beside them): this tree's header, and a copy of it with every fault of $Faults planted, one of them on at a
# run (Fault("name")): its part has to fail.
# The run holds a shared ticket of tools/tw's GPU lock (expected: about 60 s; stopped at 240 s an exe: beside other jobs of the card it overran 60 s with every line PASS); -NoLock: the caller holds it. No software drawing: there is no -Warp.
# -Step build: the exes alone (through the build queue), run: what is built. -Parts: only these ("first": one shader with the debug layer, always first).
# The build needs a renodx-twattila.addon64 build's include folder (part host: the embedded shaders): build\twattila.include, or -Include.
param([switch]$NoLock, [string]$Parts = 'all', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Include = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fast_geometry_shader'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$twattila = Join-Path $repairRoot 'src\games\twattila'
# A fault is one or more changed places; each place is found once.
$Faults = @(
  @{ Name = 'mark_never_read'; Parts = 'mark', 'order'; Places = @(, @('  } else if (!same_card) {', '  } else if (!same_card || Fault("mark_never_read")) {')) },
  @{ Name = 'testing_left'; Parts = 'mark', 'order'; Places = @(, @('  if (!alive || mark->lost.load()) return;', '  if (!alive || mark->lost.load() || Fault("testing_left")) return;')) },
  @{ Name = 'open_by_a_stranger'; Parts = , 'order'; Places = @(
      @('    if (!mark->wrote_testing && !mark->refusal_unsaved) return;', '    if (!mark->wrote_testing && !mark->refusal_unsaved && !Fault("open_by_a_stranger")) return;'),
      @("  if (state.device == nullptr) return;`n  const bool alive", "  if (state.device == nullptr) {`n    if (Fault(`"open_by_a_stranger`")) internal::EndMark(&internal::mark, true);`n    return;`n  }`n  const bool alive"),
      @('  if (device != nullptr && device == internal::state.device) {', '  if (device != nullptr && (device == internal::state.device || Fault("open_by_a_stranger"))) {')) },
  @{ Name = 'open_at_the_device_end_only'; Parts = , 'order'; Places = @(
      @('  internal::EndMark(&internal::mark, alive &&', '  internal::EndMark(&internal::mark, alive && (!Fault("open_at_the_device_end_only") || device_ends) &&'),
      @('inline void Uninstall() {', "static bool device_ends = false;`ninline void Uninstall() {"),
      # The place as the fault above left it.
      @("Fault(`"open_by_a_stranger`"))) {`n    Uninstall();", "Fault(`"open_by_a_stranger`"))) {`n    device_ends = true;`n    Uninstall();")) },
  @{ Name = 'made_before_the_mark'; Parts = , 'check'; Places = @(, @('      if (internal::mark.saved_version.load() < state.round_mark) break;', '      if (internal::mark.saved_version.load() < state.round_mark && !Fault("made_before_the_mark")) break;')) },
  @{ Name = 'soldiers_before_the_mark'; Parts = , 'order'; Places = @(, @('    if (internal::mark.saved_version.load() < pattern->mark_version) return nullptr;', '    if (internal::mark.saved_version.load() < pattern->mark_version && !Fault("soldiers_before_the_mark")) return nullptr;')) },
  @{ Name = 'flush_on_the_frame_thread'; Parts = 'mark', 'check', 'order'; Places = @(, @('  SubmitThreadpoolWork(mark->worker);', "  if (Fault(`"flush_on_the_frame_thread`")) {`n    WriteMark(mark);`n    return;`n  }`n  SubmitThreadpoolWork(mark->worker);")) },
  @{ Name = 'loss_counted_before_good_only'; Parts = 'mark', 'proven'; Places = @(, @('  if (mark->lost.exchange(true) || !drawing) return;', '  if (mark->lost.exchange(true) || !drawing || (Fault("loss_counted_before_good_only") && !mark->record.good.empty())) return;')) },
  @{ Name = 'good_for_all'; Parts = , 'proven'; Places = @(, @('        if (!ready(pattern)) continue;', '        if (!ready(pattern) && (!Fault("good_for_all") || pattern.proven || !pattern.shader) && (!Fault("good_for_late_ones") || pattern.proven || pattern.soldier_frames == 0)) continue;')) },
  @{ Name = 'good_for_late_ones'; Parts = , 'proven'; Places = @() },  # in the place above
  @{ Name = 'lifted_for_good'; Parts = , 'mark'; Places = @(, @('  } else if (lift && !record.lifted) {', '  } else if (lift && (!record.lifted || Fault("lifted_for_good"))) {')) },
  @{ Name = 'refused_at_the_first_hole'; Parts = , 'holes'; Places = @(, @('          if (!state.drawn_again && (pixel ==', '          if (!state.drawn_again && !Fault("refused_at_the_first_hole") && (pixel ==')) },
  @{ Name = 'not_cleared_a_frame_before'; Parts = , 'holes'; Places = @(, @('      context->ClearRenderTargetView(target.Get(), CLEARED.data());', '      if (!Fault("not_cleared_a_frame_before")) context->ClearRenderTargetView(target.Get(), CLEARED.data());')) },
  @{ Name = 'parts_not_compared'; Parts = , 'holes'; Places = @(, @('plain[at] != by_nvidia[at]) {', 'plain[at] != by_nvidia[at] && !Fault("parts_not_compared")) {')) },
  @{ Name = 'first_alone'; Parts = , 'wrong'; Places = @(, @('          if (pixel != check.reference[index]) {', '          if (pixel != check.reference[index] && (state.next == 1 || !Fault("first_alone"))) {')) },
  @{ Name = 'no_query'; Parts = , 'support'; Places = @(, @('status != 0 || !supported) {', '(status != 0 || !supported) && !Fault("no_query")) {')) },
  @{ Name = 'form_claimed'; Parts = , 'form'; Places = @(
      @('  if (state.phase == internal::Phase::STOPPED) return std::format(', '  if (state.phase == internal::Phase::STOPPED && !Fault("form_claimed")) return std::format('),
      @('  if (state.checked == 0) return', '  if (state.checked == 0 && !Fault("form_claimed")) return')) },
  @{ Name = 'once_a_start'; Parts = , 'device'; Places = @(, @("  state = {};`n  internal::last_draw_frame.store(0);", "  if (!Fault(`"once_a_start`")) state = {};`n  internal::last_draw_frame.store(0);")) },
  @{ Name = 'unload_left_out'; Parts = , 'host'; File = 'soldier_host.hpp'; Places = @(, @("  fast_geometry_shader::Uninstall();`n", "  if (!Fault(`"unload_left_out`")) fast_geometry_shader::Uninstall();`n")) },
  @{ Name = 'vertex_number_first'; Parts = , 'host'; File = 'soldier_host.hpp'; Places = @(, @('.primitive_id_first = number != "vertex",', '.primitive_id_first = number != "vertex" && !Fault("vertex_number_first"),')) },
  @{ Name = 'loss_not_told'; Parts = , 'host'; File = 'soldier_host.hpp'; Places = @(, @('    device_loss::note_removed.store(fast_geometry_shader::NoteDeviceLoss', '    if (!Fault("loss_not_told")) device_loss::note_removed.store(fast_geometry_shader::NoteDeviceLoss')) },
  @{ Name = 'any_vendor'; Parts = , 'vendor'; Places = @(, @('  if (!dlaa_bridge::OnNvidia() || device == nullptr', '  if ((!dlaa_bridge::OnNvidia() && !Fault("any_vendor")) || device == nullptr')) },
  @{ Name = 'bindings_left'; Parts = , 'bindings'; Places = @(
      @('      context->GSSetShader(nullptr, nullptr, 0);', '      if (!Fault("bindings_left")) context->GSSetShader(nullptr, nullptr, 0);'),
      @('      context1->SwapDeviceContextState(game_state.Get(), nullptr);', '      if (!Fault("bindings_left")) context1->SwapDeviceContextState(game_state.Get(), nullptr);')) },
  @{ Name = 'made_on_the_frame_thread'; Parts = 'check', 'time'; Places = @(, @('D3D11_CREATE_DEVICE_SINGLETHREADED) == 0;', 'D3D11_CREATE_DEVICE_SINGLETHREADED) == 0 && !Fault("made_on_the_frame_thread");')) }
)
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $testBuild
  if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
  if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h" }
  $changed = Join-Path $testBuild 'faults\src\games\twattila'
  New-Item -ItemType Directory -Force -Path $changed | Out-Null
  foreach ($file in 'fast_geometry_shader.hpp', 'soldier_host.hpp') {
    $header = [IO.File]::ReadAllText((Join-Path $twattila $file)).Replace("`r`n", "`n")
    foreach ($fault in $Faults | Where-Object { $(if ($_.File) { $_.File } else { 'fast_geometry_shader.hpp' }) -eq $file }) {
      foreach ($place in $fault.Places) {
        if (([regex]::Matches($header, [regex]::Escape($place[0]))).Count -ne 1) { throw "$file has no single '$($place[0])' ($($fault.Name))" }
        $header = $header.Replace($place[0], $place[1])
      }
    }
    # Its own folder is not the tree's: the headers beside it by their paths there.
    $header = $header.Replace('#include "../../utils/', '#include "src/utils/').Replace('#include "./', '#include "src/games/twattila/')
    [IO.File]::WriteAllText((Join-Path $changed $file), $header)
  }
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O1', '/MT', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
  $includes = @('/I', $repairRoot, '/I', $twattila, '/I', $Include, '/I', "$repairRoot\external\reshade", '/I', "$repairRoot\external\frozen\include", '/I', "$repairRoot\external\Detours\include", '/I', "$repairRoot\external\gtl\include", '/I', "$repairRoot\external\meshoptimizer\src")
  $sources = @("$PSScriptRoot\tests.cpp", "$repairRoot\external\meshoptimizer\src\indexgenerator.cpp")
  $libraries = @('/link', '/OPT:REF', '/OPT:ICF', 'user32.lib', 'advapi32.lib', 'shell32.lib', 'ole32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'dxguid.lib', 'd3dcompiler.lib', 'dbghelp.lib')
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @includes @sources /Fe:fast_geometry_shader.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'fast geometry shader test compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags /I (Join-Path $testBuild 'faults') @includes @sources /Fe:fast_geometry_shader_faults.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'fast geometry shader faults compile failed' }
}
if ($Step -eq 'build') { return }
$dump = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso'
$asked = $Parts.Split(',')
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_fast_geometry_shader (GPU)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2
}
$exits = @()
try {
  $runs = @()
  if ($Parts -eq 'all' -or $asked -contains 'first') { $runs += , @('fast_geometry_shader.exe', 'first') }
  if ($Parts -eq 'all') { $runs += @(, @('fast_geometry_shader.exe', 'all')) + @(, @('fast_geometry_shader.exe', 'time')) }
  foreach ($part in $asked | Where-Object { $_ -notin 'all', 'first' }) { $runs += , @('fast_geometry_shader.exe', $part) }
  foreach ($fault in $Faults) {
    foreach ($part in $fault.Parts) {
      if ($Parts -eq 'all' -or $asked -contains $part) { $runs += , @('fast_geometry_shader_faults.exe', $part, $fault.Name) }
    }
  }
  foreach ($run in $runs) {
    $arguments = @("`"$twattila`"", "`"$dump`"") + $run[1..($run.Count - 1)]
    $out = Join-Path $testBuild "$($run[1..($run.Count - 1)] -join '_').log"
    $process = Start-Process -FilePath (Join-Path $testBuild $run[0]) -ArgumentList $arguments -WorkingDirectory $testBuild -NoNewWindow -PassThru -RedirectStandardOutput $out
    $handle = $process.Handle  # keeps the exit code
    if (-not $process.WaitForExit(240000)) {
      Stop-CardProgram $process
      throw "stopped after 240 s: $($run -join ' ')"
    }
    $lines = Get-Content -LiteralPath $out
    $lines | Where-Object { $_ -match '^(PASS|FAIL|DEVICE|form:|time:|run |debug|----)' } | ForEach-Object { if ($run.Count -lt 3 -or $_ -match 'CONTROL|DEVICE') { $_ } }
    $exits += $process.ExitCode
    # A lost device, or an exe that crashed: nothing more is drawn.
    if ($process.ExitCode -notin 0, 1) { throw "exit $($process.ExitCode): $($run -join ' '); no further run" }
    if ($run[1] -eq 'first' -and $process.ExitCode -ne 0) { throw 'the first shader alone failed: no further run' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if (($exits | Where-Object { $_ -ne 0 }).Count -ne 0) { throw "fast geometry shader test failed (exits $($exits -join ', '))" }
'FAST GEOMETRY SHADER: every row PASS'
