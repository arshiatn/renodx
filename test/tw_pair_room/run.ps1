# pair_room.exe (tests.cpp, R-2412, R-3474): NRD for the torches and the paths, refused for want of video memory, comes once there is room.
# CPU only (no GPU, no lock). The header is copied with each planted fault's line edited in place (found exactly once, else the run stops):
# as it ships unless tw_pair_mutant names the fault. -Build: the program's folder.
param([string]$Build = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_pair_room') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))  # the maintainer's excluded folder
$ErrorActionPreference = 'Stop'
$header = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\..\src\games\twattila\dlaa_helper\rt_pair_room.hpp')).Replace("`r`n", "`n")
$faults = @(
  @{ N = 1; Anchor = '(60u << '; Edit = '(60u << (tw_pair_mutant == 1 ? 0u : 1u) * ' },
  @{ N = 2; Anchor = 'std::min(refusals_, 6u)'; Edit = 'std::min(refusals_, (tw_pair_mutant == 2 ? 20u : 6u))' },
  @{ N = 3; Anchor = '      refused_ = false;'; Edit = '      refused_ = tw_pair_mutant == 3;' },
  @{ N = 4; Anchor = 'void Made() { refusals_ = 0; }'; Edit = 'void Made() { refusals_ = (tw_pair_mutant == 4 ? refusals_ : 0u); }' },
  @{ N = 5; Anchor = 'std::min(unread, needed)'; Edit = '(tw_pair_mutant == 5 ? 0u : std::min(unread, needed))' },
  @{ N = 6; Anchor = 'static_cast<int32_t>(again_frame_ - frame) <= 0'; Edit = '(tw_pair_mutant == 6 ? again_frame_ <= frame : static_cast<int32_t>(again_frame_ - frame) <= 0)' },
  @{ N = 28; Anchor = '((scene != 0) ? '; Edit = '((scene != 0) ? tw_pair_mutant != 28 && ' },
  @{ N = 29; Anchor = '(waits_ && scene_was_there_)'; Edit = '(waits_ && scene_was_there_ && tw_pair_mutant != 29)' },
  @{ N = 30; Anchor = 'frame - looked_frame_ >= PairRoom::LEAVING_FRAMES'; Edit = 'frame - looked_frame_ >= (tw_pair_mutant == 30 ? 1u : PairRoom::LEAVING_FRAMES)' },
  @{ N = 31; Anchor = '(room + scene >= needed)'; Edit = '(room + scene >= needed || tw_pair_mutant == 31)' }
)
foreach ($fault in $faults) {
  $count = ([regex]::Matches($header, [regex]::Escape($fault.Anchor))).Count
  if ($count -ne 1) { throw "fault $($fault.N): its line found $count times (want 1): $($fault.Anchor)" }
  $header = $header.Replace($fault.Anchor, $fault.Edit)
}
New-Item -ItemType Directory -Force -Path $Build | Out-Null
[IO.File]::WriteAllText((Join-Path $Build 'rt_pair_room.hpp'), $header.Replace("#pragma once`n", "#pragma once`ninline int tw_pair_mutant = 0;`n"), (New-Object System.Text.UTF8Encoding $false))
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W4 /I $Build "$PSScriptRoot\tests.cpp" /Fe:pair_room.exe
if ($LASTEXITCODE -ne 0) { throw 'pair_room compile failed' }
& (Join-Path $Build 'pair_room.exe')
if ($LASTEXITCODE -ne 0) { throw 'pair_room failed' }
exit 0
