# A new scene's first pictures with rays (tests.cpp; R-3130), on a D3D11 device. Needs a twattila build's include folder
# (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# -Step build, then run (the card is never waited for in a build slot), or both. -OutDir: where the exes go.
# CONTROLS: this tree's headers with one text of rt_core.hpp changed ($Controls: From, To); Rows: the rows that must fail.
# -Only: those controls (by name) alone; -NoControls: the tree's own exe alone.
param([ValidateSet('build', 'run', 'all')][string]$Step = 'all', [string]$OutDir = '', [string]$Include = '', [string[]]$Only = @(), [switch]$NoControls, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_first_ray_pictures') (Split-Path -Leaf $repairRoot) }
$external = Join-Path $repairRoot 'external'
$twattila = Join-Path $repairRoot 'src\games\twattila'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$prepare = '      PrepareClusterSet(native, set_key, compact_indices.Get(), index_format, index_offset, arguments.first_index, arguments.index_count, true);'
$Controls = @(
  # The limit of 16 sets a picture back, in each of its three places.
  @{ Name = 'limit_indices'; Rows = 'a'; From = '  if (runtime.frame < mesh.copied_frame + 2) return;'; To = '  if (runtime.frame < mesh.copied_frame + 2 || runtime.set_builds >= 16u) return;' },
  @{ Name = 'limit_vertices'; Rows = 'b'; From = '    if (runtime.frame < mesh.vertices_frame + 2) return;'; To = '    if (runtime.frame < mesh.vertices_frame + 2 || runtime.set_builds >= 16u) return;' },
  @{ Name = 'limit_left_out'; Rows = 'c'; From = $prepare
     To = '      static std::pair<uint64_t, uint32_t> begun = {}; if (begun.first != runtime.frame) begun = {runtime.frame, 0u}; if (!runtime.cluster_meshes.contains(set_key) && begun.second++ >= 16u) return;' + "`n" + $prepare },
  # The second man's corners.
  @{ Name = 'other_man'; Rows = 'd'; From = '        const D3D11_BOX range = {.left = first_vertex * 16, .top = 0, .front = 0,'
     To = '        first_vertex += arguments.index_count; const D3D11_BOX range = {.left = first_vertex * 16, .top = 0, .front = 0,' },
  # The gate: the first request taken for an answer (as before 12-25's review); without its limit; without the helpers that never make a
  # set; shut again by a new mesh; not shut by a new scene, by the helper's new scene; that frame's draws not told; a set without room in
  # the request taken for one that is there.
  @{ Name = 'open_at_once'; Rows = 'egu'; From = 'runtime.sets_wait_frames >= 3 && runtime.sets_on_way == 0'; To = 'runtime.sets_on_way == 0' },
  @{ Name = 'no_end'; Rows = 'f'; From = 'if (ready || runtime.sets_wait_frames >= hit_textures::PROBE_LISTS) {'; To = 'if (ready) {' },
  @{ Name = 'compact_only'; Rows = 'g'; From = 'runtime.sets_wait_frames >= 3 && runtime.sets_on_way == 0'; To = 'dlaa_bridge::CompactState() != 0 && runtime.sets_wait_frames >= 3 && runtime.sets_on_way == 0' },
  @{ Name = 'shut_again'; Rows = 'h'; From = '  if (traced && runtime.sets_wait) {'; To = '  runtime.sets_wait = runtime.sets_wait || runtime.sets_on_way != 0; if (traced && runtime.sets_wait) {' },
  @{ Name = 'scene_not_told'; Rows = 'i'; From = '  WaitForSets();'; To = '' },
  @{ Name = 'helper_not_told'; Rows = 't'; From = '    internal::WaitForSets();'; To = '' },
  @{ Name = 'draws_not_told'; Rows = 't'; From = 'hit_textures::pages.MasksOnTheirWay() || runtime.sets_wait;'; To = 'hit_textures::pages.MasksOnTheirWay();' },
  @{ Name = 'request_full'; Rows = 's'; From = 'if (set_state == SET_NOT_YET || (set_state == SET_MADE && !blocks)) {'; To = 'if (set_state == SET_NOT_YET) {' },
  # The upscaler's reset dropped; a set told as sent before a request took it; a write into the indices not looked at; the read-backs kept.
  @{ Name = 'reset_dropped'; Rows = 'j'; From = '  if (counts && runtime.uncounted_frame + 1 > runtime.traced_frame + 1) {'; To = '  if (false) {' },
  @{ Name = 'sent_early'; Rows = 'k'; From = '      runtime.new_sets.push_back(set_key);'; To = '      runtime.new_sets.push_back(set_key); mesh.sent = true;' },
  @{ Name = 'write_unseen'; Rows = 'l'; From = '  if (mesh.rewritten_frame != 0) {'; To = '  if (false) {' },
  @{ Name = 'corners_kept'; Rows = 'r'; From = '  mesh.corners.Reset();'; To = '' },
  # The game's thread's time a picture: without its limit; its unit wrong.
  @{ Name = 'no_time_limit'; Rows = 'v'; From = '  if (runtime.sets_wait && runtime.set_main_ticks > most_ticks) return;'; To = '' },
  @{ Name = 'limit_in_seconds'; Rows = 'v'; From = 'frequency.QuadPart * SET_MAIN_MS / 1000;'; To = 'frequency.QuadPart * SET_MAIN_MS;' },
  # The soldiers' room told only behind a picture that counts; the gate open for the sets while the masks still come.
  @{ Name = 'room_not_told'; Rows = 'w'; From = 'std::max(runtime.traced_frame + 1, runtime.uncounted_frame + 1)'; To = '(runtime.traced_frame + 1)' },
  # The room as the loose triangles leave it; the same in the first picture alone, whose draws don't know yet that they can be small.
  @{ Name = 'loose_fill_room'; Rows = 'w'; From = 'if (runtime.unit_room && runtime.sets_wait && (runtime.sets_wait_frames < 3 || runtime.sets_on_way != 0)) {'; To = 'if (false) {' },
  @{ Name = 'first_fills_room'; Rows = 'w'; From = '(runtime.sets_wait_frames < 3 || runtime.sets_on_way != 0)'; To = '(runtime.sets_on_way != 0)' },
  @{ Name = 'sets_alone'; Rows = 'x'; From = 'runtime.sets_on_way == 0 && !masks_wait;'; To = 'runtime.sets_on_way == 0;' }
)
if ($Only) { $Controls = @($Controls | Where-Object { $_.Name -in $Only }) }
if ($NoControls) { $Controls = @() }

if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $header = [IO.File]::ReadAllText((Join-Path $twattila 'rt_core.hpp')).Replace("`r`n", "`n")
  $compiles = @()
  foreach ($control in @(@{ Name = '' }) + $Controls) {
    $includes = @('/I', $repairRoot, '/I', $twattila, '/I', $Include, '/I', "$external\reshade", '/I', "$external\frozen\include", '/I', "$external\Detours\include", '/I', "$external\gtl\include")
    $exe = 'first_pictures.exe'
    if ($control.Name) {
      if (([regex]::Matches($header, [regex]::Escape($control.From))).Count -ne 1) { throw "rt_core.hpp has no single '$($control.From)'" }
      $arm = Join-Path $OutDir $control.Name
      $changed = Join-Path $arm 'src\games\twattila'
      New-Item -ItemType Directory -Force -Path $changed | Out-Null
      # The folder's headers too: rt_scene.hpp takes rt_core.hpp from beside itself.
      Copy-Item -Path (Join-Path $twattila '*.hpp') -Destination $changed -Force
      [IO.File]::WriteAllText((Join-Path $changed 'rt_core.hpp'), $header.Replace($control.From, $control.To))
      $includes = @('/I', $arm) + $includes
      $exe = "first_pictures_$($control.Name).exe"
    }
    while (@($compiles | Where-Object { -not $_.Process.HasExited }).Count -ge 3) { Start-Sleep -Milliseconds 200 }
    $arguments = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations') + $includes +
        @("$PSScriptRoot\tests.cpp", "/Fo:$exe.obj", "/Fe:$exe", '/link', '/OPT:REF', '/OPT:ICF', "$external\Detours\lib.X64\detours.lib", 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib', 'psapi.lib')
    $process = Start-Process -FilePath 'C:\Program Files\LLVM\bin\clang-cl.exe' -ArgumentList @($arguments | ForEach-Object { "`"$_`"" }) -WorkingDirectory $OutDir -NoNewWindow -PassThru `
        -RedirectStandardOutput "$exe.out.txt" -RedirectStandardError "$exe.err.txt"
    $null = $process.Handle  # kept, so ExitCode can be read after its end
    $compiles += @{ Exe = $exe; Process = $process }
  }
  foreach ($compile in $compiles) {
    $compile.Process.WaitForExit()
    if ($compile.Process.ExitCode -ne 0) {
      Get-Content -LiteralPath "$($compile.Exe).out.txt", "$($compile.Exe).err.txt" | Select-String -Pattern 'error' | Select-Object -First 20
      throw "First ray pictures: compile failed ($($compile.Exe))"
    }
  }
}
if ($Step -eq 'build') { return }

$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  # Measured at the first run; 1,100 meshes of 4 M triangles stand in the captured buffers and in this process.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_first_ray_pictures (GPU), expected 3 min' -Kind 'shared' -NeedVramGb 3 -NeedRamGb 3 -SettleS 0
}
$bad = @()
try {
  Set-Location -LiteralPath $OutDir
  & (Join-Path $OutDir 'first_pictures.exe')
  if ($LASTEXITCODE -ne 0) { $bad += 'the tree' }
  foreach ($control in $Controls) {
    "CONTROL $($control.Name) (its rows $($control.Rows) must fail):"
    & (Join-Path $OutDir "first_pictures_$($control.Name).exe") $control.Rows
    if ($LASTEXITCODE -ne 0) { $bad += $control.Name }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad) { throw "First ray pictures: not as they must be: $($bad -join ', ')" }
exit 0
