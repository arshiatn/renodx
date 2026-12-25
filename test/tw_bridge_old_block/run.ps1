# Every older addon's block on a mapping of its true size, read by this helper (tests.cpp; CPU only, no window), then its
# control build (CONTROL_BLOCK_VIEW_ALONE: the view alone), whose own check is that the short blocks are unreadable. amd64.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bridge_old_block'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
foreach ($build in @(@{ Name = 'old_block'; Defines = @() }, @{ Name = 'old_block_control'; Defines = @('/DCONTROL_BLOCK_VIEW_ALONE') })) {
  $defines = $build.Defines
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @defines /I $repairRoot "$PSScriptRoot\tests.cpp" "/Fe:$($build.Name).exe" /link user32.lib
  if ($LASTEXITCODE -ne 0) { throw "$($build.Name) compile failed" }
  Invoke-Fault $build.Name { & (Join-Path $testBuild "$($build.Name).exe") } -IsFault ($build.Name -ne 'old_block')
  if ($LASTEXITCODE -ne 0) { throw "$($build.Name) failed" }
}
