# The depth levels (tests.cpp) and three planted faults of the view's part, each of which must fail. -Step build (a build slot) / run (the
# card's ticket): one half; both without it.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_depth_levels'
$testBuild = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_depth_levels_$Architecture") (Split-Path -Leaf $repairRoot)
# Name, the header's text (once in it), its replacement: rounded down to the last level's texels; the whole depth; the caller's share left out.
$faults = @(
  @('down', 'return std::min((pixels + WHOLE - 1) / WHOLE * WHOLE, size);', 'return std::min(pixels / WHOLE * WHOLE, size);'),
  @('whole', 'return std::min((pixels + WHOLE - 1) / WHOLE * WHOLE, size);', 'return size;'),
  @('share', 'static_cast<UINT>(std::ceil(share * static_cast<float>(size)))', 'size'))
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  # Test programs only in the maintainer's excluded folder, one a worktree.
  New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
  # Compile the production header with only allocation call sites routed through
  # failure-injection forwarding functions. No runtime patching or COM interception.
  $source = Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\depth_levels.hpp')
  $source = $source.Replace('#include <embed/shaders.h>', '// Test supplies the real shader compiled at runtime.')
  foreach ($method in @('CreateTexture2D', 'CreateShaderResourceView', 'CreateUnorderedAccessView')) {
    if (-not $source.Contains("device->$method(")) { throw "Missing production injection site: $method" }
    $source = $source.Replace("device->$method(", "Test$method(device.Get(), ")
  }
  Set-Location -LiteralPath $testBuild
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  foreach ($fault in @(, @('', '', '')) + $faults) {
    $name, $from, $to = $fault
    if ($name -and ([regex]::Matches($source, [regex]::Escape($from))).Count -ne 1) { throw "$name`: its text is not in depth_levels.hpp once" }
    Set-Content -LiteralPath (Join-Path $testBuild 'depth_levels_under_test.hpp') -Value $(if ($name) { $source.Replace($from, $to) } else { $source })
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot /I $testBuild /I "$repairRoot\src\games\twattila" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" "/Fe:depth_recovery$name.exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
    if ($LASTEXITCODE -ne 0) { throw "Depth-level regression compile failed $name" }
  }
}
if ($Step -eq 'build') { exit 0 }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $testBuild 'depth_recovery.exe') (Join-Path $repairRoot 'src\games\twattila\depth_levels.cs_5_0.hlsl')
if ($LASTEXITCODE -ne 0) { throw 'Depth-level regression failed' }
foreach ($fault in $faults) {
  $lines = @(Invoke-OnCard (Join-Path $testBuild "depth_recovery$($fault[0]).exe") @((Join-Path $repairRoot 'src\games\twattila\depth_levels.cs_5_0.hlsl'), 'view'))
  if ($LASTEXITCODE -eq 0 -or -not @($lines | Where-Object { $_ -match '^FAIL .*other == 0 && past == 0' }).Count) { throw "planted fault $($fault[0]) not caught" }
  "planted fault $($fault[0]): caught"
}
