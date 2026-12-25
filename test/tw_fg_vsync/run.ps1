# One V-Sync under frame generation (tests.cpp, R-2798): the game's covered present goes without it only while the helper
# showed the frame with it. Then the same on a header with a planted fault, which must fail; and that OnReshadePresent
# clears the word before its first way out and sets it from the helper's own report. CPU only (no GPU, no lock).
# -Out: the build folder.
param([string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fg_vsync') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
$header = (Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\frame_generation.hpp')) -replace "`r`n", "`n"
$onPresent = [regex]::Match($header, '(?s)inline void OnReshadePresent\(.*?\n\}\n').Value
$clear = $onPresent.IndexOf('helper_syncs.store(false')
$set = $onPresent.IndexOf('helper_syncs.store(state.presenting && ((dlaa_bridge::FrameGenerationPresented() >> 16) & 1u) != 0u')
if ($clear -lt 0 -or $clear -gt $onPresent.IndexOf('return;') -or $set -lt $onPresent.IndexOf('dlaa_bridge::PresentFrame(')) {
  throw 'FAIL: OnReshadePresent does not clear helper_syncs before its first return, or does not set it from the helper''s report after its present'
}
'PASS: OnReshadePresent clears the word first and sets it from the helper''s report after its present'
$note = "    sync_interval.store(interval, std::memory_order_relaxed);`n"
$change = "    if (helper_syncs.load(std::memory_order_relaxed)) {`n      interval = 0;`n    }`n"
if (-not $header.Contains($note + $change)) { throw 'FAIL: PresentNotingInterval is not in the form the planted fault knows' }
Set-Content -LiteralPath (Join-Path $Out 'planted.hpp') -Value $header.Replace($note + $change, $change + $note) -Encoding utf8
$includes = 'src\games\twattila', 'external\reshade', 'external\frozen\include', 'external\Detours\include', 'external\gtl\include' | ForEach-Object { '/I', (Join-Path $repairRoot $_) }
foreach ($build in @(@('fg_vsync', 'src/games/twattila/frame_generation.hpp'), @('fg_vsync_planted', (Join-Path $Out 'planted.hpp').Replace('\', '/')))) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "/DFRAME_GENERATION_HEADER=<$($build[1])>" /I $repairRoot @includes "$PSScriptRoot\tests.cpp" "/Fo:$($build[0]).obj" "/Fe:$($build[0]).exe" /link user32.lib d3d11.lib dxgi.lib advapi32.lib
  if ($LASTEXITCODE -ne 0) { throw "$($build[0]) compile failed" }
}
& (Join-Path $Out 'fg_vsync.exe')
if ($LASTEXITCODE -ne 0) { throw 'FG V-Sync test failed' }
$planted = Invoke-Fault 'the planted fault' { & (Join-Path $Out 'fg_vsync_planted.exe') }
if ($LASTEXITCODE -eq 0) { throw 'FAIL: the planted fault was not caught' }
"PASS: the planted fault is caught ($(@($planted)[-1]))"
exit 0  # the last planted fault ended its program with an error, as it must
