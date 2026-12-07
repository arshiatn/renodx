# twattila/spot.hpp's test (tests.cpp): one process, every case. -Mutants: each of the design's A mutants (d_spot_capture_1204.md
# section 4, KSPOI's S7 / M2, the tick guard, KSPOI2 / KSPOI3's speed, render size and bookmark, S6's disk floor) put into a
# copy of spot.hpp in turn (testbin\tw_spot_<arch>\mutant\src\games\twattila\spot.hpp, its own includes made absolute,
# found first through /I), the test built and run again: each must fail. The worktree's spot.hpp is never written (SPOI
# N15: a killed run left a mutant in it); its sha256 is checked after the run.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [switch]$Mutants)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_spot'
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_spot_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
# A build that fails is never a kill (it throws); a run at most 120 s (a hang is killed: a failure). Each build its own exe
# name (a process held by a scanner keeps its file), deleted after its run.
$script:builds = 0
function Build-Run([string[]]$first = @()) {
  $exe = Join-Path $testBuild "spot_$($PID)_$((++$script:builds)).exe"
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @($first | ForEach-Object { '/I', $_ }) /I $repairRoot /I $testRoot /I "$external\reshade" /I "$external\reshade\include" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" /I "$external\json\single_include" "$testRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib | Write-Host
  if ($LASTEXITCODE -ne 0) { throw 'Spot test: compile failed' }
  $run = Start-Process -FilePath $exe -NoNewWindow -PassThru -RedirectStandardOutput "$testBuild\spot_out.txt" -RedirectStandardError "$testBuild\spot_err.txt"
  [void]$run.Handle
  if (-not $run.WaitForExit(120000)) { Stop-Process -Id $run.Id -Force; [void]$run.WaitForExit(10000); return 'hung (killed)' }
  Get-Content -LiteralPath "$testBuild\spot_out.txt", "$testBuild\spot_err.txt" | Write-Host
  $code = $run.ExitCode
  Remove-Item -LiteralPath $exe, ($exe -replace '\.exe$', '.lib'), ($exe -replace '\.exe$', '.exp') -ErrorAction SilentlyContinue
  if ($code -ne 0) { return "exit $code" }
  return 'passed'
}
$result = Build-Run
if ($result -ne 'passed') { throw "Spot test: $result" }
if (-not $Mutants) { return }
$spot = Join-Path $repairRoot 'src\games\twattila\spot.hpp'
$sha = (Get-FileHash -LiteralPath $spot).Hash
$mutantRoot = Join-Path $testBuild 'mutant'
$mutant = Join-Path $mutantRoot 'src\games\twattila\spot.hpp'
New-Item -ItemType Directory -Force -Path (Split-Path $mutant) | Out-Null
$twattila = (Split-Path $spot).Replace('\', '/')
$original = [IO.File]::ReadAllText($spot).Replace('#include "../../', "#include `"$(Split-Path (Split-Path $twattila))/".Replace('\', '/')).Replace('#include "./', "#include `"$twattila/")
# name, the text in spot.hpp, the mutant's
$list = @(
  @('register the present without RENODX_TW_SPOT', 'if (GetEnvironmentVariableW(L"RENODX_TW_SPOT", nullptr, 0) <= 1) return;', 'if (false) return;'),
  @('ArmNow without the label', 'pass_dump::ArmNow(std::format("2 {}", name));', 'pass_dump::ArmNow("2");'),
  @('spot.json without settings', 'pass_dump::SettingsJson(), camera_json', 'std::string(), camera_json'),
  @('the hotkey without Shift', 'runtime->is_key_pressed(VK_F9 + key_slot) && runtime->is_key_down(VK_SHIFT)', 'runtime->is_key_pressed(VK_F9 + key_slot)'),
  @('"Saved" without complete.txt', 'entry.path() / "complete.txt"', 'entry.path()'),
  @('"Saved" without done.txt', 'entry.path() / "done.txt"', 'entry.path()'),
  @('a second press on a used slot accepted', 'key_slot >= 0 && !state.slots[key_slot].empty()', 'false'),
  @('the still camera without the pitch', ' && std::abs(end_camera.pitch - spot.camera.pitch) <= STILL_DEGREES;', ';'),
  @('the still camera without the yaw wrap', 'std::min(yaw_change, 360.f - yaw_change) <= STILL_DEGREES', 'yaw_change <= STILL_DEGREES'),
  @('the still limit exclusive', 'std::abs(end_camera.position[0] - spot.camera.position[0]) <= STILL_METRES', 'std::abs(end_camera.position[0] - spot.camera.position[0]) < STILL_METRES'),
  @('the bookmark copied under another name', 'folder / "bookmark" / spot.bookmark_path.filename()', 'folder / "bookmark" / "other"'),
  @('the tick from a short v3 block', 'header[0] < 3 || header[1] < BLOCK_V3_BYTES', 'header[0] < 3'),
  @('the speed of the last moving window', 'if (state.speed_moved[0] && state.speed_moved[1] && moved) {', 'if (moved) { state.speed_rate = (*tick - state.speed_tick) * 1000. / static_cast<double>(now_ms - state.speed_ms);'),
  @('the speed without the window before', 'state.speed_moved[0] && state.speed_moved[1] && moved', 'state.speed_moved[1] && moved'),
  @('the speed over every poll (no 1 s window)', 'tick && now_ms - state.speed_ms >= SPEED_WINDOW_MS', 'tick'),
  @('the render size not from frame_history', '.render_size = {(render_width == 0 ? width : render_width), (render_height == 0 ? height : render_height)},', '.render_size = {width, height},'),
  @('the render size without the 0 fallback', '(render_width == 0 ? width : render_width)', 'render_width'),
  @('the wait as a difference (wraps after the marker''s press)', 'now_ms >= spot.pressed_ms + state.wait_ms', 'now_ms - spot.pressed_ms >= state.wait_ms'),
  @('the disk floor not checked', 'free_bytes < pass_dump::FREE_DISK_BYTES + SPOT_BYTES', 'false'),
  @('the disk floor exclusive', 'free_bytes < pass_dump::FREE_DISK_BYTES + SPOT_BYTES', 'free_bytes <= pass_dump::FREE_DISK_BYTES + SPOT_BYTES'),
  @('the bookmark copied only at the end','(ending || std::filesystem::file_time_type::clock::now() >= spot.pressed_file_time + BOOKMARK_SLACK)', '(ending)')
)
# The copy unchanged must pass (its includes resolve), else every kill would be a compile failure's.
[IO.File]::WriteAllText($mutant, $original)
if ((Build-Run $mutantRoot) -ne 'passed') { throw 'Spot test: the unchanged copy did not pass' }
$killed = 0
foreach ($m in $list) {
  $count = ([regex]::Matches($original, [regex]::Escape($m[1]))).Count
  if ($count -ne 1) { throw "mutant '$($m[0])': its text is in spot.hpp $count times" }
  [IO.File]::WriteAllText($mutant, $original.Replace($m[1], $m[2]))
  $r = Build-Run $mutantRoot
  if ($r -eq 'passed') { "MUTANT SURVIVED: $($m[0])" } else { ++$killed; "mutant killed ($r): $($m[0])" }
}
Remove-Item -LiteralPath $mutantRoot -Recurse -Force
if ((Get-FileHash -LiteralPath $spot).Hash -ne $sha) { throw 'spot.hpp changed during the mutant run' }
"mutants killed $killed of $($list.Count)"
if ($killed -ne $list.Count) { throw 'a mutant survived' }
