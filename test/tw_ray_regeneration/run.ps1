# AMD FSR Ray Regeneration in the helper (R-2413): driver.cpp runs dlaa_helper/rrg_d3d12.hpp and the rt_rrg_*.hlsl passes
# against mock.cpp, a stand-in for AMD's loader. No AMD denoiser runs; AMD's real loader answers one version query.
# -Step build (inside build_lock, cached_build.ps1 in front), then -Step run. -Cells: driver.cpp's cells, with -Mutants the faults' names (none: all).
# -Mutants: also build (build) or run (run) changed copies of the headers; each must fail in the cell it names.
# Cell recorded reads <Out>\recordings.tiles: python -I recording.py <Out>\recordings.tiles <recorded frame's folder>... -Recordings: one made before, copied
# there. Without it the cell says SKIPPED and -Mutants says NOT CAUGHT for tiles_half_full.
# -Bin: the folder of dxc.exe. -Fsr: AMD's kit (Kits\FidelityFX). -Out: the test's folder.
param([ValidateSet('build', 'run')][string]$Step = 'build', [string[]]$Cells = @(), [switch]$Mutants, [string]$Bin = '', [string]$Fsr = '', [string]$Out = '', [string]$Recordings = '')
$ErrorActionPreference = 'Stop'
$Cells = @($Cells | ForEach-Object { $_ -split ',' })  # one word through powershell -File
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Fsr -eq '') { $Fsr = Join-Path $root 'build\downloads\fsr\extracted\FidelityFX-SDK-2.4.0\Kits\FidelityFX' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_ray_regeneration') (Split-Path -Leaf $root) }
New-Item -ItemType Directory -Force -Path $Out, (Join-Path $Out 'without_dispatch') | Out-Null
if ($Recordings) { Copy-Item -LiteralPath $Recordings -Destination (Join-Path $Out 'recordings.tiles') -Force }
$helper = Join-Path $root 'src\games\twattila\dlaa_helper'

# name, cell, file, what it says once, what the mutant says.
$changes = @(
  @('mark_after', 'children', 'rrg_d3d12.hpp', 'Inside(RrgLibrary* library, RrgStep step) : library_(library), step_(step) { library_->Raise(step_); }', 'Inside(RrgLibrary* library, RrgStep step) : library_(library), step_(step) {}'),
  @('not_sticky', 'errors', 'rrg_d3d12.hpp', '    if (refused_[static_cast<size_t>(place)]) return true;', ''),
  @('spoiled_set_kept', 'errors', 'rrg_d3d12.hpp', '      set_->spoiled = true;', ''),
  @('spoiled_between', 'errors', 'rrg_d3d12.hpp', '    if (set_->spoiled) {  // by another place''s error since Begin', '    if (false) {'),
  @('early_destroy', 'library', 'rrg_d3d12.hpp', '    library_->Destroy(handle_, objects, device_, fence, value);', '    library_->Destroy(handle_, objects, device_, fence, 0);'),
  @('set_fence_lost', 'library', 'rrg_d3d12.hpp', '        fence = set_->fence;', '        // lost'),
  @('loss_forgotten', 'library', 'rrg_d3d12.hpp', 'LastDispatch() const { return value_; }', 'LastDispatch() const { return (dispatches_ != 0 ? value_ : 0); }'),
  @('messages_unasked', 'library', 'rrg_d3d12.hpp', 'if (!configured_ && (identity', 'if (configured_ && (identity'),
  @('grid_projection_left', 'words', 'rrg_d3d12.hpp', 'sent_camera_.projection[0] *= static_cast<float>(request.render_size[0]) / static_cast<float>(size_[0] * request.scale);', ''),
  @('grid_middle_left', 'words', 'rrg_place.hpp', '((covered[0] - static_cast<float>(render_size[0])) * 0.5f)', '0.f'),
  @('tiles_half_full', 'recorded', 'rrg_place.hpp', 'RRG_ENOUGH_TILES = 16;', 'RRG_ENOUGH_TILES = 256;'),
  @('raw_unseen', 'pictures', 'rrg_place.hpp', 'raw * 10 >= noisy * 9', 'raw > noisy'),
  @('still_unseen', 'pictures', 'rrg_d3d12.hpp', '      last_tiles = tiles;', '      if (whole) last_tiles = tiles;'),
  @('nothing_held_forgives', 'host', 'rrg_d3d12.hpp', 'if (ask.row_moved && kind_', 'if (!ask.asked && kind_'),
  @('refused_away_stays', 'host', 'rrg_d3d12.hpp', 'if (asked && !refused && made_none) {', 'if (false && made_none) {'),
  @('gap_unseen', 'host', 'rrg_d3d12.hpp', 'if (decision_.dispatch && !recorded_) {', 'if (false) {'),
  @('let_go', 'host', 'rrg_d3d12.hpp', '    if (library_ != nullptr) Release();', ''),
  @('pass_unmade', 'errors', 'rrg_d3d12.hpp', 'if (asked && !refused && programs == RrgHandle::State::REFUSED) {', 'if (false) {'),
  @('check_unmade', 'errors', 'rrg_d3d12.hpp', 'made = made && SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(programs->pipelines[index].GetAddressOf())));', 'const bool one = SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(programs->pipelines[index].GetAddressOf()))); if (!one && index == 1) return; made = made && one;'),
  @('finish_unmade', 'errors', 'rrg_d3d12.hpp', 'made = made && SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(programs->pipelines[index].GetAddressOf())));', 'const bool one = SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(programs->pipelines[index].GetAddressOf()))); if (!one && index == 2) return; made = made && one;'),
  @('size_alone', 'errors', 'rrg_d3d12.hpp', 'std::ranges::find(refused_sizes_, SizeKey{size[0], size[1], signals, checkerboard}) != refused_sizes_.end()', 'std::ranges::find_if(refused_sizes_, [&](const SizeKey& key) { return key[0] == size[0] && key[1] == size[1]; }) != refused_sizes_.end()'),
  @('validation_always', 'library', 'rrg_d3d12.hpp', '(setup_.details ? static_cast<uint32_t>(FFX_DENOISER_ENABLE_VALIDATION) : 0u)', 'static_cast<uint32_t>(FFX_DENOISER_ENABLE_VALIDATION)'),
  @('default_refused_twice', 'errors', 'rrg_d3d12.hpp', '        handle->context = nullptr;
        handle->pinned', '        handle->pinned'),
  @('checkerboard_even', 'words', 'rrg_d3d12.hpp', '(CheckerboardOrigin() != 0 ? RRG_CHECKERBOARD_ODD : 0u)', '0u'),
  @('checkerboard_still', 'words', 'rrg_d3d12.hpp', '((checkerboard_ & parts[part]) != 0 ? CheckerboardOrigin() : 0u)', '0u'),
  @('view_depth_left', 'words', 'rrg_d3d12.hpp', '(request.view_down_z ? RRG_VIEW_DOWN_Z : 0u)', '0u'),
  @('eye_left', 'words', 'rrg_place.hpp', '  if (eye[3] != 0.f) {', '  if (false) {'),
  @('last_eye_left', 'words', 'rrg_d3d12.hpp', 'RrgWithoutShift(ask.previous_view_projection, ask.eye)', 'RrgWithoutShift(ask.previous_view_projection, {})'),
  @('view_projection_left', 'words', 'rrg_d3d12.hpp', 'sent_camera_.projection[8 + column] *= -1.f;', 'sent_camera_.projection[8 + column] *= 1.f;'),
  @('bindings_left', 'words', 'rrg_d3d12.hpp', '      bind(FINISH);', '      list->SetPipelineState(programs_->pipelines[FINISH].Get());'),
  @('shown_unchecked', 'pictures', 'rrg_place.hpp', '      decision.show = state_ == RrgState::SHOWN;', '      decision.show = true;'),
  @('no_probe', 'pictures', 'rrg_place.hpp', 'state_ == RrgState::SHOWN && since_reset_ % PROBE_EVERY == 0', 'false'),
  @('device_kept', 'children', 'rrg_d3d12.hpp', '    handle->device.Reset();', '    handle->device.Get()->AddRef();'),
  @('waiting_kept', 'children', 'rrg_d3d12.hpp', '          if (waiting.device.Get() != device) return false;', '          return false;'),
  @('null_context', 'errors', 'rrg_d3d12.hpp', '    if (code == FFX_API_RETURN_OK && handle->context != nullptr) {
      Say(', '    if (code == FFX_API_RETURN_OK) {
      Say('),
  @('position_sign', 'words', 'rrg_place.hpp', '    camera->position[index] = -(', '    camera->position[index] = ('),
  @('matrix_jitter_left', 'words', 'rrg_d3d12.hpp', 'request.jitter[0] + (camera_.shift[0] * 0.5f', 'request.jitter[0] + (camera_.shift[0] * 0.f'),
  @('matrix_jitter_turned', 'words', 'rrg_d3d12.hpp', 'request.jitter[1] - (camera_.shift[1]', 'request.jitter[1] + (camera_.shift[1]'),
  @('motion_with_jitter', 'words', 'rrg_place.hpp', 'rows[line + column] -= shear * rows[12 + column];', 'rows[line + column] -= 0.f * shear;'),
  @('load_forgiven', 'marker', 'rrg_marker.hpp', '    if (LoadStopped()) return;', ''),
  @('idle_kept', 'host', 'rrg_d3d12.hpp', '    if (!handle_ || frame - asked_frame_ <= RRG_IDLE_FRAMES) return;', '    if (frame == asked_frame_ || frame != asked_frame_) return;'),
  @('room_unasked', 'errors', 'rrg_d3d12.hpp', 'if (memory.totalUsageInBytes > room) {', 'if (false) {'),
  @('throw_ends', 'errors', 'fsr_create_lock.hpp', '  } catch (...) {', '  } catch (const std::exception&) {'),
  @('end_counts', 'library', 'rrg_d3d12.hpp', '      marker_.EndedHere();', ''),
  @('end_lowered', 'library', 'rrg_d3d12.hpp', '    ended_ = true;', ''),
  @('stall_forgotten', 'library', 'rrg_d3d12.hpp', '        if (counts) {
          Lower(RrgStep::FIRST_FRAMES);
        }', '        Lower(RrgStep::FIRST_FRAMES);'),
  @('kill_counts', 'marker', 'rrg_marker.hpp', '(!perhaps_a_kill || file_->perhaps_kills >= 2)', 'true'),
  @('start_kill_counts', 'marker', 'rrg_marker.hpp', 'perhaps_a_kill = stopped_in != RrgStep::NONE', 'perhaps_a_kill = stopped_in == RrgStep::DISPATCH'),
  @('load_kill_counts', 'marker', 'rrg_marker.hpp', 'perhaps_a_kill = stopped_in != RrgStep::NONE', 'perhaps_a_kill = stopped_in >= RrgStep::CREATE'),
  @('fault_is_kill', 'marker', 'rrg_marker.hpp', ' && !faulted', '')
)

if ($Step -eq 'build') {
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  $dxc = Join-Path $Bin 'dxc.exe'
  foreach ($pass in 'pack', 'finish') {
    foreach ($place in 'trace', 'bounce', 'reflect', 'torches') {
      & $dxc -nologo -T cs_6_5 -E main -O3 -D "RRG_$($place.ToUpper())" -Fo (Join-Path $Out "${pass}_$place.cso") (Join-Path $helper "rt_rrg_$pass.hlsl")
      if ($LASTEXITCODE -ne 0) { throw "rt_rrg_$pass.hlsl ($place) did not compile" }
    }
  }
  & $dxc -nologo -T cs_6_5 -E main -O3 -Fo (Join-Path $Out 'check.cso') (Join-Path $helper 'rt_rrg_check.hlsl')
  if ($LASTEXITCODE -ne 0) { throw 'rt_rrg_check.hlsl did not compile' }
  $clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/D_WINDOWS', "-imsvc$Fsr\api\include", "-imsvc$Fsr\denoisers\include")
  & $clang @flags /W4 -Wno-missing-designated-field-initializers -Wno-deprecated-declarations -ferror-limit=0 /DRENODX_TW_RRG_TEST "$PSScriptRoot\driver.cpp" "/Fo$Out\driver.obj" "/Fe:$Out\driver.exe" /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'driver.cpp did not compile' }
  # /EHc-: its extern "C" functions may throw, as AMD's do.
  & $clang @flags /EHc- /LD "$PSScriptRoot\mock.cpp" "/Fo$Out\mock.obj" "/Fe:$Out\amd_fidelityfx_loader_dx12.dll" /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'mock.cpp did not compile' }
  & $clang @flags /DMOCK_WITHOUT_DISPATCH /LD "$PSScriptRoot\mock.cpp" "/Fo$Out\without_dispatch\mock.obj" "/Fe:$Out\without_dispatch\amd_fidelityfx_loader_dx12.dll" /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'mock.cpp without ffxDispatch did not compile' }
  # An empty file: it must be there and nobody may load it.
  foreach ($folder in $Out, (Join-Path $Out 'without_dispatch')) { [IO.File]::WriteAllBytes((Join-Path $folder 'amd_fidelityfx_denoiser_dx12.dll'), [byte[]]@()) }
  if ($Mutants) {
    foreach ($change in $changes) {
      if ($Cells.Count -ne 0 -and $Cells -notcontains $change[0]) { continue }
      $tree = Join-Path $Out "mutant\$($change[0])"
      foreach ($part in 'src\games\twattila\dlaa_helper', 'test\tw_ray_regeneration') {
        New-Item -ItemType Directory -Force -Path (Join-Path $tree $part) | Out-Null
        Copy-Item -Path (Join-Path $root "$part\*") -Include '*.hpp', '*.h', '*.cpp' -Destination (Join-Path $tree $part) -Force
      }
      Copy-Item -LiteralPath (Join-Path $root 'test\tw_device.hpp') -Destination (Join-Path $tree 'test') -Force
      foreach ($shared in 'dlaa_bridge.h', 'nrd_settings.hpp') { Copy-Item -LiteralPath (Join-Path $root "src\games\twattila\$shared") -Destination (Join-Path $tree 'src\games\twattila') -Force }
      $file = Join-Path $tree "src\games\twattila\dlaa_helper\$($change[2])"
      $text = [IO.File]::ReadAllText($file).Replace("`r`n", "`n")
      $before = $change[3].Replace("`r`n", "`n")
      if ($text.Split([string[]]@($before), [StringSplitOptions]::None).Count -ne 2) { throw "$($change[0]): $($change[2]) must say once: $before" }
      [IO.File]::WriteAllText($file, $text.Replace($before, $change[4].Replace("`r`n", "`n")))
      & $clang @flags /DRENODX_TW_RRG_TEST "$tree\test\tw_ray_regeneration\driver.cpp" "/Fo$tree\driver.obj" "/Fe:$Out\driver_$($change[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib
      if ($LASTEXITCODE -ne 0) { throw "mutant $($change[0]) did not compile" }
    }
  }
  return
}

$env:RENODX_RRG_REAL_LOADER = Join-Path $Fsr 'signedbin\amd_fidelityfx_loader_dx12.dll'
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ray_regeneration (mock)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
$failed = $false
try {
  if (-not $Mutants) {
    & (Join-Path $Out 'driver.exe') $Out @Cells 2>&1 | Tee-Object -FilePath (Join-Path $Out 'last_run.txt')
    $failed = $LASTEXITCODE -ne 0
  } else {
    $env:RENODX_RRG_FIRST_FAILURE = '1'
    foreach ($change in $changes) {
      if ($Cells.Count -ne 0 -and $Cells -notcontains $change[0]) { continue }
      $log = Join-Path $Out "mutant_$($change[0]).txt"
      & (Join-Path $Out "driver_$($change[0]).exe") $Out $change[1] 2>&1 | Out-File -FilePath $log -Encoding utf8
      $code = $LASTEXITCODE
      $lines = @(Get-Content -LiteralPath $log | Where-Object { $_ -like 'FAIL *' })
      # Caught: by a bar of its cell. A crash, a card that is not there or a log without a line is not.
      if ($code -ne 1 -or $lines.Count -eq 0 -or $lines[0].StartsWith('FAIL the card, the mock or the passes')) {
        $failed = $true
        "MUTANT NOT CAUGHT: $($change[0]) in $($change[1]) (exit $code): $(if ($lines.Count -ne 0) { $lines[0] } else { 'no line' })"
      } else {
        "caught: $($change[0]) in $($change[1]) (exit $code): $($lines[0])"
      }
    }
  }
} finally {
  Exit-GpuLock -Record $record
}
if ($failed) { throw 'tw_ray_regeneration failed' }
