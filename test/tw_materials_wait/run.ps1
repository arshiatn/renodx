# materials_wait.exe (tests.cpp, R-2987): the hits' materials wait for ReSTIR PT's video memory. CPU only (no GPU, no lock).
# The header is copied with each planted fault's line edited in place (found exactly once, else the run stops): as it ships unless
# tw_wait_mutant names the fault. -Build: the program's folder.
param([string]$Build = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_materials_wait') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))  # the maintainer's excluded folder
$ErrorActionPreference = 'Stop'
$header = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\..\src\games\twattila\dlaa_helper\rt_materials_wait.hpp')).Replace("`r`n", "`n")
$faults = @(
  @{ N = 1; Anchor = 'over_ = over_ || (waits_ && since_ >= LEAVING);'; Edit = 'over_ = tw_wait_mutant != 1 && (over_ || (waits_ && since_ >= LEAVING));' },
  @{ N = 39; Anchor = 'since_ >= LEAVING'; Edit = 'since_ >= (tw_wait_mutant == 39 ? 1u : LEAVING)' },
  @{ N = 2; Anchor = 'away_ = ((!PathsAsked() || on_its_way) ? 0u : away_ + 1);'; Edit = 'away_ = ((!PathsAsked() || on_its_way || tw_wait_mutant == 2) ? 0u : away_ + 1);' },
  @{ N = 3; Anchor = 'paths.wants_room)'; Edit = '(paths.wants_room || tw_wait_mutant == 3))' },
  @{ N = 4; Anchor = 'return unasked_ < 2; }'; Edit = 'return unasked_ < (tw_wait_mutant == 4 ? 1u : 2u); }' },
  @{ N = 5; Anchor = '&& !paths.never &&'; Edit = '&& (!paths.never || tw_wait_mutant == 5) &&' },
  @{ N = 6; Anchor = '(!over_ && paths.refused'; Edit = '((!over_ || tw_wait_mutant == 6) && paths.refused' },
  @{ N = 29; Anchor = 'return PathsAsked() && away_ < PT_AWAY'; Edit = 'return (!over_ || tw_wait_mutant != 29) && PathsAsked() && away_ < PT_AWAY' },
  @{ N = 46; Anchor = 'return waits_ || over_;'; Edit = 'return waits_ || (over_ && tw_wait_mutant != 46);' }
)
foreach ($fault in $faults) {
  $count = ([regex]::Matches($header, [regex]::Escape($fault.Anchor))).Count
  if ($count -ne 1) { throw "fault $($fault.N): its line found $count times (want 1): $($fault.Anchor)" }
  $header = $header.Replace($fault.Anchor, $fault.Edit)
}
New-Item -ItemType Directory -Force -Path $Build | Out-Null
[IO.File]::WriteAllText((Join-Path $Build 'rt_materials_wait.hpp'), $header.Replace("#pragma once`n", "#pragma once`ninline int tw_wait_mutant = 0;`n"), (New-Object System.Text.UTF8Encoding $false))
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W4 /I $Build "$PSScriptRoot\tests.cpp" /Fe:materials_wait.exe
if ($LASTEXITCODE -ne 0) { throw 'materials_wait compile failed' }
& (Join-Path $Build 'materials_wait.exe')
if ($LASTEXITCODE -ne 0) { throw 'materials_wait failed' }
exit 0
