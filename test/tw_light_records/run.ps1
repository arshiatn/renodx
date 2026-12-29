# R-1678 T1 (tests.cpp): no torch of a real battle is cut on the CPU; the add-on's own light read and pick over the 12-18
# logs of two battles, on the graphics card (a GPU ticket: -Kind). Needs a twattila build's include folder (rt_scene.hpp's
# embedded shaders): -Include, by default build\twattila.include.
# -Limits: new (the tree's), or a changed copy of a header or two in the place of the tree's, which must fail; several in one call: their
# build step compiles what they all read once, and the programs side by side. list (MAX_LOCAL_LIGHTS
# 8,192), ring (POINT_LIGHT_BYTES 512 KB), old (both; for -Time), screen (the
# screen-space copy alone 512 KB: the two sizes apart), room (a draw's count not limited by the room left in
# the ring: copies past its end; always alone on the card).
# Of Torch and Fire Lights "All": turn (no turn before the trace), cut (told to the history by neither line: at
# the ring's turn, right after it), views (a torch of two views by its first record), off (the list kept with the row off).
# Of the light log: camera (from the frame that reads), unlit (none for a frame without a light draw).
# Of the draws: mask (the traced mask asked for where the torches are only read), family (the screen-space shadows for a point-shadowed
# light's draw).
# Of NVIDIA's score: channel (the brightest one for the luminance), near (1 m at least), behind (no penalty), buffer (its 20 m not in
# the campaign map's units), direction (the view's length left in).
# -Time: a frame's cost in place of the check. -Logs: renodx_light_records_*.bin, night1's window 1 first.
# -Step: build alone (inside build_lock.py's hold), run alone (what was built).
# -Out: the build folder (test programs only in the maintainer's excluded folder).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [ValidateSet('new', 'list', 'ring', 'old', 'screen', 'room', 'turn', 'cut', 'views', 'off', 'battle', 'note', 'late', 'dark', 'camera', 'unlit', 'mask', 'family', 'channel', 'near', 'behind', 'buffer', 'direction')][string[]]$Limits = @('new'), [switch]$Time,
      [string[]]$Logs = @(), [string]$Include = '', [string]$Out = '',
      [ValidateSet('shared', 'exclusive')][string]$Kind = 'shared', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
# build_cache: side by side
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_light_records'
$testbin = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin'
if ($Logs.Count -eq 0) {
  $runs = Join-Path $testbin 'attila64_1124\ab_runs'
  $Logs = @(1..5 | ForEach-Object { "$runs\20261218_033125_AB\1_B64P-lb18eidn1\renodx_light_records_$_.bin" }) +
          @(1..3 | ForEach-Object { "$runs\20261218_033553_AB\1_B64P-lb18eidctb\renodx_light_records_$_.bin" })
}
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if (-not (Test-Path -LiteralPath "$Include\embed\shaders.h")) { throw "no embed\shaders.h in $Include (build renodx-twattila first, or -Include)" }
if ($Out -eq '') { $Out = Join-Path (Join-Path $testbin 'tw_light_records') (Split-Path -Leaf $repairRoot) }
$Out = (New-Item -ItemType Directory -Force -Path $Out).FullName
if ($Step -ne 'run') {
  $twattila = Join-Path $repairRoot 'src\games\twattila'
  $edits = @(
    @{ File = 'rt_core.hpp'; New = 'MAX_LOCAL_LIGHTS = 32768;'; Old = 'MAX_LOCAL_LIGHTS = 8192;'; In = 'list', 'old' },
    @{ File = 'screen_space_lights.hpp'; New = 'POINT_LIGHT_BYTES = 1024 * 1024;'; Old = 'POINT_LIGHT_BYTES = 512 * 1024;'; In = 'ring', 'old', 'screen' },
    @{ File = 'rt_scene.hpp'; New = 'using screen_space_lights::POINT_LIGHT_BYTES;'; Old = 'constexpr UINT POINT_LIGHT_BYTES = 1024 * 1024;'; In = @('screen') },
    @{ File = 'rt_scene.hpp'; New = 'std::min(instance_count, (internal::POINT_LIGHT_BYTES - used) / stride)'; Old = 'std::min(instance_count, internal::POINT_LIGHT_BYTES / stride)'; In = @('room') },
    @{ File = 'rt_scene.hpp'; New = '  TurnLightRing(native, traced_light_frame >> 2);'; Old = ''; In = @('turn') },
    @{ File = 'rt_scene.hpp'; New = 'history.BeginFrame(frame, camera_cut::frame_cut.load(std::memory_order_relaxed))'; Old = 'history.BeginFrame(frame, false)'; In = @('cut') },
    @{ File = 'rt_scene.hpp'; New = ' || std::ranges::binary_search(main_places, light.light)'; Old = ''; In = @('views') },
    @{ File = 'rt_core.hpp'; New = '    runtime.light_history.Clear();'; Old = ''; In = @('off') },
    @{ File = 'rt_scene.hpp'; New = '        copies.clear();'; Old = ''; In = @('battle') },
    @{ File = 'rt_scene.hpp'; New = '  anti_aliasing::NoteMainCamera(main_camera.Get());'; Old = ''; In = @('note') },
    @{ File = 'rt_scene.hpp'; New = '  if (camera_cut::frame_cut.load(std::memory_order_relaxed)) {'; Old = '  if (false) {'; In = 'late', 'cut' },
    @{ File = 'rt_scene.hpp'; New = ' && red >= 0.f && green >= 0.f && blue >= 0.f && red + green + blue > 0.f'; Old = ''; In = @('dark') },
    @{ File = 'rt_scene.hpp'; New = '.view_projection = light_id_fill.view_projection,'; Old = '.view_projection = internal::runtime.traced_view_projection,'; In = @('camera') },
    @{ File = 'rt_scene.hpp'; New = '      if (light_id_logged && light_id_fill.copies.empty()) {'; Old = '      if (false) {'; In = @('unlit') },
    @{ File = 'rt_scene.hpp'; New = '  if (traced) {'; Old = '  if (collected) {'; In = @('mask') },
    @{ File = 'rt_scene.hpp'; New = '!traced && light_instances.enabled == nullptr && screen_space'; Old = '!traced && screen_space'; In = @('family') },
    @{ File = 'rt_core.hpp'; New = '(light.colour[0] * 0.2126f) + (light.colour[1] * 0.7152f) + (light.colour[2] * 0.0722f)'; Old = 'std::max({light.colour[0], light.colour[1], light.colour[2]})'; In = @('channel') },
    @{ File = 'rt_core.hpp'; New = 'least_distance_squared = 0.01f * RangeScale() * RangeScale();'; Old = 'least_distance_squared = 1.f;'; In = @('near') },
    @{ File = 'rt_core.hpp'; New = 'BEHIND_CAMERA_PENALTY = 0.05f;'; Old = 'BEHIND_CAMERA_PENALTY = 1.f;'; In = @('behind') },
    @{ File = 'rt_core.hpp'; New = 'BEHIND_CAMERA_BUFFER * RangeScale();'; Old = 'BEHIND_CAMERA_BUFFER;'; In = @('buffer') },
    @{ File = 'rt_core.hpp'; New = 'std::max(std::hypot(w_row[0], w_row[1], w_row[2]), std::numeric_limits<float>::min());'; Old = '1.f;'; In = @('direction') }
  )
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  $detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
  $flags = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations') +
    @($repairRoot, $Include, "$repairRoot\external\reshade", "$repairRoot\external\frozen\include", "$repairRoot\external\Detours\include", "$repairRoot\external\gtl\include" | ForEach-Object { '/I', $_ })
  # What rt_core.hpp includes, without a header that $edits change.
  $shared = @('#include <windows.h>', '#include <d3d11_4.h>') + ('anti_aliasing.hpp', 'light_bounce.hpp', 'grass_picture.hpp', 'hit_texture_writes.hpp', 'kept_casters.hpp', 'kept_lights.hpp', 'light_stacks.hpp', 'object_places.hpp',
    'pixel_coverage.hpp', 'ray_regeneration.hpp', 'rays_preset.hpp', 'rt_light_table.hpp', 'rt_material_forms.h', 'soldier_reach.hpp', 'unreal_meshes.hpp' | ForEach-Object { "#include `"src/games/twattila/$_`"" })
  $once = @(if ($Limits.Count -gt 1) { New-PrecompiledPart $shared "$Out\part_$Architecture" $flags })
  foreach ($limit in $Limits) {
    $build = Join-Path $Out "${limit}_$Architecture"
    New-Item -ItemType Directory -Force -Path $build | Out-Null
    Set-Location -LiteralPath $build
    $texts = @{}
    foreach ($edit in $edits | Where-Object { $limit -in $_.In }) {
      if (-not $texts[$edit.File]) { $texts[$edit.File] = [IO.File]::ReadAllText((Join-Path $twattila $edit.File)) }
      if (-not $texts[$edit.File].Contains($edit.New)) { throw "$($edit.File) changed: update run.ps1" }
      $texts[$edit.File] = $texts[$edit.File].Replace($edit.New, $edit.Old)
    }
    $overlays = @(foreach ($file in $texts.Keys) {
      [IO.File]::WriteAllText("$build\$file", $texts[$file])
      Get-OverlayWords (Join-Path $twattila $file) "$build\$file"
    })
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @once @overlays "$testRoot\tests.cpp" /Fe:light_records.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "Light records test compile failed ($limit)" }
  }
}
if ($Step -eq 'build') { return }
$mode = if ($Time) { 'time' } else { 'check' }
if (-not $Time) { $env:RENODX_TW_LIGHT_ID_LOG = '4' }  # this shell's test exe alone: the row "log"
foreach ($limit in $Limits) {
  $build = Join-Path $Out "${limit}_$Architecture"
  $record = $null
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  if (Test-Path -LiteralPath $lockModule) {
    Import-Module $lockModule -Force
    $ticket = if ($limit -eq 'room' -or $Kind -eq 'exclusive') { @{ Kind = 'exclusive' } } else { @{ Kind = 'shared'; NeedVramGb = 3; NeedRamGb = 1 } }
    $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_light_records $limit ($Architecture)" -SettleS 0 @ticket
  }
  try {
    $run = Start-Process (Join-Path $build 'light_records.exe') -ArgumentList (@($mode) + @($Logs | ForEach-Object { "`"$_`"" })) -NoNewWindow -PassThru -RedirectStandardOutput "$build\last_run.txt"
    $null = $run.Handle
    $ended = $run.WaitForExit(120000)
    if (-not $ended) { Stop-CardProgram $run }
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
  $printed = Get-Content -LiteralPath "$build\last_run.txt"
  $printed
  if (-not $ended) { throw 'Light records test: no end after 120 s, stopped' }
  $code = $run.ExitCode
  'exit code 0x{0:X8}' -f $code
  if ($Time -or $limit -eq 'new') {
    if ($code -ne 0) { throw 'Light records test failed' }
  } else {
    $expected = @{ list = 'FAIL logs: .* window 1, .*: 1384 missing there'; ring = 'FAIL two battles'; old = 'FAIL limits|FAIL logs'; screen = 'FAIL screen: .*524288 bytes beside a ring of 1048576'; room = 'FAIL (device|full)'
                   turn = 'FAIL all: the last torch'; cut = 'FAIL all: after a camera cut \(three'; views = 'FAIL all: a torch of two views'; off = 'FAIL all: the row off'; battle = 'FAIL all: the next battle'; note = 'FAIL all: a camera 1 km away'; late = 'FAIL all: after a camera cut seen only'; dark = 'FAIL all: torches that are off'
                   camera = 'FAIL log view: .* 0 hold their own'; unlit = 'FAIL log unlit: 0 of'
                   mask = 'FAIL collected, the screen-space ones on'; family = 'FAIL cutscene, the rays off'
                   channel = 'FAIL score: .*wrong: battle, green, red'; near = 'FAIL score: .*wrong: battle, 0\.3 m'; behind = 'FAIL score: .*wrong: battle, 5 m behind'
                   buffer = 'FAIL score: .*wrong: campaign 0\.1, 5 m behind'; direction = 'FAIL score: .*wrong: battle, a long view' }[$limit]
    # room: or the read of the row `full` runs off the 1 MB readback's end: an access violation right after the row before it.
    $past = $limit -eq 'room' -and $code -eq -1073741819 -and @($printed)[-1] -match '^PASS log unlit:'
    if (-not $past -and ($code -ne 1 -or -not ($printed -match $expected))) { throw "The old limit ($limit) was not caught" }
    "CAUGHT: $limit"
  }
}
