# The shared code under every game's add-on, its parts that need no graphics card (tests.cpp). As shipped: every check
# passes. Then once a planted fault (plant.py), whose own part must fail. -Architecture: x64 (all parts) or x86 (without
# Dead Unit Detail). -OutDir: another folder for the programs. -Only: some faults alone, names with commas; none: no fault.
param([ValidateSet('x64', 'x86')][string]$Architecture = 'x64', [string]$OutDir = '', [string]$Only = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$external = Join-Path $repoRoot 'external'
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_shared_code_$Architecture") (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$testBuild = (Resolve-Path -LiteralPath $testBuild).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $(if ($Architecture -eq 'x64') { 'amd64' } else { 'x86' }) -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x64') { 'x86_64-pc-windows-msvc' } else { 'i686-pc-windows-msvc' }
$libraries = @('user32.lib', 'gdi32.lib', 'advapi32.lib', 'shell32.lib', 'ole32.lib', 'd3d9.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'dxguid.lib', 'version.lib')
if ($Architecture -eq 'x64') { $libraries += "$external\Detours\lib.X64\detours.lib" }
$ErrorActionPreference = 'Continue'
$failed = @()

$plants = @([pscustomobject]@{ Name = 'as_shipped'; Part = '' })
foreach ($line in @(& python -I (Join-Path $PSScriptRoot 'plant.py'))) {
  $name, $architectures, $part = $line.Split('|')
  if ($architectures.Split(' ') -notcontains $Architecture) { continue }
  if ($Only -and $Only.Split(',') -notcontains $name) { continue }
  $plants += [pscustomobject]@{ Name = $name; Part = $part }
}
if ($plants.Count -lt 2 -and $Only -ne 'none') { throw "no planted fault to run (-Only $Only)" }

foreach ($plant in $plants) {
  $roots = @($repoRoot)
  if ($plant.Part) {
    & python -I (Join-Path $PSScriptRoot 'plant.py') $repoRoot (Join-Path $testBuild 'planted') $plant.Name
    if ($LASTEXITCODE -ne 0) { $failed += "$($plant.Name): not planted"; continue }
    $roots = @((Join-Path $testBuild 'planted'), $repoRoot)
  }
  $includes = @($roots) + @("$external\reshade", "$external\reshade\include", "$external\gtl\include", "$external\frozen\include", "$external\Detours\include") | ForEach-Object { '/I'; $_ }
  $program = Join-Path $testBuild "$($plant.Name).exe"
  if (Test-Path -LiteralPath $program) { Remove-Item -LiteralPath $program }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /DNDEBUG -Wno-deprecated-declarations `
    @includes (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$program" "/Fo:$($plant.Name).obj" /link @libraries 2>&1 | ForEach-Object { "$_" }
  if (-not (Test-Path -LiteralPath $program)) { $failed += "$($plant.Name): does not compile"; continue }
  $output = @(& $program 2>&1 | ForEach-Object { "$_" })
  $code = $LASTEXITCODE
  $red = @($output | Where-Object { $_ -like 'FAIL *' })
  if (-not $plant.Part) {
    $output
    if ($code -ne 0) { $failed += "as shipped (exit $code)" }
  } elseif ($code -eq 1 -and @($red | Where-Object { $_.StartsWith("FAIL $($plant.Part)") }).Count -gt 0) {
    "PASS fault $($plant.Name): caught ($($red -join ' | '))"
  } else {
    $output
    $failed += "fault $($plant.Name): exit $code, not caught by '$($plant.Part)'"
  }
}
if ($failed) {
  "FAILED tw_shared_code ${Architecture}: $($failed -join '; ')"
  exit 1
}
"PASS tw_shared_code $Architecture ($($plants.Count - 1) planted faults caught)"
exit 0
