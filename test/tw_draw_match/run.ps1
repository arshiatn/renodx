# twattila/draw_match.hpp (tests.cpp): who a draw was in the last frame. No device, no game, no build needed. -Step build: the exe
# alone (the build queue); -Step run: the exe made before. -Fault <name>: draw_match.hpp with that planted fault (it must fail).
# -OutDir: where it goes (default testbin\tw_draw_match_<arch>\<worktree>, the maintainer's excluded folder).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [ValidateSet('', 'draw_order', 'no_pose', 'reach_30', 'no_material', 'past_left_free')][string]$Fault = '', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_draw_match_$Architecture") (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
$exe = Join-Path $OutDir "draw_match$(if ($Fault) { "_$Fault" }).exe"
if ($Step -ne 'run') {
  $text = [IO.File]::ReadAllText((Join-Path $repoRoot 'src\games\twattila\draw_match.hpp')).Replace("`r`n", "`n")
  $faults = @{
    draw_order  = @('return std::tie(pair.matrix_differs, pair.middles, pair.pose_middles, pair.pose_axes, pair.draw, pair.past);', 'return std::tie(pair.draw, pair.matrix_differs, pair.middles, pair.pose_middles, pair.pose_axes, pair.past);')
    no_pose     = @('        if (draw.skinned) {', '        if (false) {')
    reach_30    = @('      if (distance <= reach) {', '      if (distance <= reach * 10.0) {')
    no_material = @('    Mix(&group, draw.material);', '')
    past_left_free = @('      taken[draws[index].stands_as] = true;', '')
  }
  if ($Fault) {
    if (($text.Split([string[]]@($faults[$Fault][0]), 'None')).Count -ne 2) { throw "the fault '$Fault' has no single place" }
    $text = $text.Replace($faults[$Fault][0], $faults[$Fault][1])
  }
  [IO.File]::WriteAllText((Join-Path $OutDir 'draw_match.hpp'), $text)
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W4 /I $OutDir "$PSScriptRoot\tests.cpp" "/Fe:$exe"
  if ($LASTEXITCODE -ne 0) { throw 'draw match test compile failed' }
}
if ($Step -ne 'build') {
  & $exe
  if ($LASTEXITCODE -ne 0) { throw 'draw match test failed' }
}
