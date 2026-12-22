# W7 (tests.cpp): rt_scene's shadow reader binds, the G1 readers' main-view gate (S4) against the particles' and the
# other add-ons' binds, ReShade's command list mocked, once for each value of RENODX_TW_FORWARD_SHADOWS. On the card
# (bindings only, a small shared ticket of the GPU queue). Needs build\twattila.include (a renodx-twattila.addon64
# build: rt_scene.hpp's embedded shaders; -Embed: another tree's). -Out: the build folder (test programs only in the
# maintainer's excluded folders).
# -Fault <n>: a planted fault in a copy of forward_shadows.hpp, without its static_assert (never in src): the run must
# fail. 1 a unit (111335DF) in the campaign sea's list; 2 the list without 370647E9.
# -Step build: the compile alone (under the build queue); -Step run: the test alone, compiled before; all (the default): both.
param([string]$Out = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_shadow_reader_gate'),
      [string]$Embed = '', [ValidateRange(0, 2)][int]$Fault = 0, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_shadow_reader_gate'
$external = Join-Path $repairRoot 'external'
if ($Embed -eq '') { $Embed = Join-Path $repairRoot 'build\twattila.include' }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  # The test's "src/games/twattila/forward_shadows.hpp" from here with a fault, else the tree's.
  $faultRoot = Join-Path $Out 'fault_src'
  if (Test-Path -LiteralPath $faultRoot) { Remove-Item -LiteralPath $faultRoot -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force -Path (Join-Path $faultRoot 'src\games\twattila') | Out-Null
  if ($Fault -ne 0) {
    $text = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\forward_shadows.hpp'))
    $from, $to = @(@('std::array<uint32_t, 9> CAMPAIGN_SEA = {', 'std::array<uint32_t, 10> CAMPAIGN_SEA = {0x111335DF, '),
                   @('0x370647E9, 0x450F6992, 0xA140EFBA};', '0x450F6992, 0xA140EFBA};'))[$Fault - 1]
    if ($text.Split([string[]]@($from), [StringSplitOptions]::None).Count -ne 2) { throw "-Fault ${Fault}: its line is not in forward_shadows.hpp once" }
    $assert = $text.IndexOf('static_assert(')
    $text = $text.Remove($assert, $text.IndexOf(');', $text.IndexOf('}(),', $assert)) + 2 - $assert)
    $text = $text.Replace($from, $to).Replace('#include "./', '#include "src/games/twattila/')
    if ($Fault -eq 2) { $text = $text.Replace('uint32_t, 9> CAMPAIGN_SEA', 'uint32_t, 8> CAMPAIGN_SEA') }
    [IO.File]::WriteAllText((Join-Path $faultRoot 'src\games\twattila\forward_shadows.hpp'), $text)
  }
  # The compiler's messages into compile.log (its warnings on stderr are no failure; its exit code is).
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations "/I$faultRoot" /I $repairRoot "/I$Embed" /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" /Fe:shadow_reader_gate.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
    ForEach-Object { "$_" } | Out-File (Join-Path $Out 'compile.log') -Encoding utf8
  $compiled = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($compiled -ne 0) {
    Select-String -LiteralPath (Join-Path $Out 'compile.log') -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw 'shadow reader gate test compile failed (compile.log)'
  }
}
if ($Step -eq 'build') { return }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shadow_reader_gate' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
$failed = @()
try {
  foreach ($switch in $null, 'all', '0') {
    $env:RENODX_TW_FORWARD_SHADOWS = $switch
    & (Join-Path $Out 'shadow_reader_gate.exe')
    if ($LASTEXITCODE -ne 0) { $failed += "'$switch'" }
  }
} finally {
  $env:RENODX_TW_FORWARD_SHADOWS = $null
  Exit-GpuLock -Record $record
}
if ($failed.Count -ne 0) { throw "shadow reader gate test failed (switch $($failed -join ', '))" }
