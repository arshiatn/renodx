# R-2514 P (tests.cpp): the places, sums, budget and growth of the ray tracing clusters (dlaa_helper/rt_cluster_places.hpp) in a
# state machine of a request's writes, waits and reads: the good code without a fault, each planted fault caught by its own
# rule, a full card, 2,000 random requests. No graphics card, no game build, seconds.
# -Log: the same rules on a helper's step log of one request (RENODX_TW_TEST_CLAS_PLACES=check or steps); -Spoil: also on it made wrong.
# -Out: the build folder (test programs only in the maintainer's excluded folder).
# Without -Log then each of $Faults, a text of the header changed in a copy: the test must fail on it.
param([string]$Log = '', [switch]$Spoil, [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_cluster_places'
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_cluster_places') (Split-Path -Leaf $repoRoot) }
if ($Log -ne '') { $Log = (Resolve-Path -LiteralPath $Log).Path }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Out
& 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /W4 -Wno-missing-designated-field-initializers "/I$repoRoot" "$testRoot\tests.cpp" /Fe:cluster_places.exe
if ($LASTEXITCODE -ne 0) { throw 'Cluster places test compile failed' }
$arguments = @()
if ($Log -ne '') { $arguments += $Log }
if ($Spoil) { $arguments += '--spoil' }
& (Join-Path $Out 'cluster_places.exe') @arguments
if ($LASTEXITCODE -ne 0) { throw 'Cluster places test failed' }
if ($Log -ne '') { return }
$Faults = @(
  # The cut goes on past a thing's end and the room is counted right; the other way round.
  @{ Name = 'cut_in_a_row'; From = 'thing_triangles - (first % thing_triangles), triangles - first'; To = 'triangles - first' },
  @{ Name = 'counted_in_a_row'; From = '(uint64_t{triangles / thing_triangles} * ((thing_triangles + MOST - 1) / MOST)) + (((triangles % thing_triangles) + MOST - 1) / MOST)'; To = '(uint64_t{triangles} + MOST - 1) / MOST' },
  @{ Name = 'far_trees_forgotten'; From = 'if ((capture_flags & dlaa_bridge::RT_SCATTERED) != 0) return 2;'; To = '' },
  @{ Name = 'instances_as_a_thing'; From = '(capture_flags & (dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_INSTANCED)) == dlaa_bridge::RT_DYNAMIC && '; To = '' },
  @{ Name = 'over_85_in_a_row'; From = 'instances <= UINT16_MAX'; To = 'instances <= dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES' },
  @{ Name = 'past_the_word'; From = ' && instances <= UINT16_MAX'; To = '' }
)
$twattila = Join-Path $repoRoot 'src\games\twattila'
$header = [IO.File]::ReadAllText((Join-Path $twattila 'dlaa_helper\rt_cluster_places.hpp'))
foreach ($fault in $Faults) {
  if (([regex]::Matches($header, [regex]::Escape($fault.From))).Count -ne 1) { throw "rt_cluster_places.hpp has no single '$($fault.From)'" }
  $changed = Join-Path $Out "$($fault.Name)\src\games\twattila"
  New-Item -ItemType Directory -Force -Path "$changed\dlaa_helper" | Out-Null
  Copy-Item -LiteralPath (Join-Path $twattila 'dlaa_bridge.h') -Destination $changed -Force
  Copy-Item -LiteralPath (Join-Path $twattila 'dlaa_helper\rt_compact_draws.h') -Destination "$changed\dlaa_helper" -Force
  [IO.File]::WriteAllText("$changed\dlaa_helper\rt_cluster_places.hpp", $header.Replace($fault.From, $fault.To))
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /Od /MT "/I$(Join-Path $Out $fault.Name)" "/I$repoRoot" "$testRoot\tests.cpp" "/Fo:$($fault.Name).obj" "/Fe:cluster_places_$($fault.Name).exe"
  if ($LASTEXITCODE -ne 0) { throw "Cluster places fault does not compile ($($fault.Name))" }
  $said = @(& (Join-Path $Out "cluster_places_$($fault.Name).exe") things)
  if ($LASTEXITCODE -ne 1) { throw "Cluster places fault not caught ($($fault.Name), exit $LASTEXITCODE)" }
  "FAULT $($fault.Name) caught: $($said | Where-Object { $_ -match 'FAIL' } | Select-Object -First 1)"
}
$global:LASTEXITCODE = 0  # the last fault's own exit code 1 is not this script's
