# A recording's cluster sets for another form (R-2514 G1, recut.cpp): builds recut, writes the sets' first poses and checks them against the
# recording. No graphics card, no game build. The rays (rays.py) and the hit check (judge.py) take a recorder helper's plays:
#   RENODX_TW_PLAY_POSES=<out>\<name>.poses, RENODX_TW_PROBE=<run folder>\probe (with rays.py's file as probe.rays), RENODX_TW_PLAY_HOLD=4;
#   the old form: RENODX_TW_TEST_TEMPLATE_HINT=0 and RENODX_TW_TEST_CLUSTER_FLAGS_OFF=1.
# -Out: the build's and the files' folder (test programs only in the maintainer's excluded folder).
param([string[]]$Recording = @(), [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_recut') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Out
& 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /W4 /DNOMINMAX -Wno-missing-designated-field-initializers "/I$repoRoot" "$PSScriptRoot\recut.cpp" /Fe:recut.exe
if ($LASTEXITCODE -ne 0) { throw 'recut compile failed' }
foreach ($folder in $Recording) {
  $name = (Split-Path -Leaf (Split-Path -Parent $folder)) + '_' + (Split-Path -Leaf $folder)
  "== $name"
  & (Join-Path $Out 'recut.exe') $folder "$Out\$name.poses" --cut keep
  if ($LASTEXITCODE -ne 0) { throw 'recut failed' }
  python -I "$PSScriptRoot\judge.py" poses $folder "$Out\$name.poses"
  if ($LASTEXITCODE -ne 0) { throw 'the poses are not the recording''s' }
}
