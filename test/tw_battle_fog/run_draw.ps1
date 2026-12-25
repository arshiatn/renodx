# The battle fog's numbers at the game's fog draw (draw.cpp, R-2417 part B, piece N). amd64, on the card (one small compute
# pass, a small shared ticket). Needs build\twattila.include (a renodx-twattila.addon64 build; -Embed: another tree's).
# -Fault <n>: a planted fault in a copy of rt_scene.hpp (never in src), the run must fail: 1 the host's test left out; 2 the
# lock held over BindFogShadows; 3 the game's two buffers in each other's place; 4 every fog draw of a frame writes.
# -Step build: the compile alone (under the build queue); -Step run: the test alone, compiled before; all: both.
# -NoLock: the caller holds the ticket.
param([string]$Out = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_battle_fog_draw'),
      [string]$Embed = '', [ValidateRange(0, 4)][int]$Fault = 0, [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
trap { if ("$_" -like 'NOT JUDGED*') { Write-Host "$_"; exit 3 }; break }  # neither caught nor missed: the caller judges a -Fault run by its exit code
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$external = Join-Path $repairRoot 'external'
if ($Embed -eq '') { $Embed = Join-Path $repairRoot 'build\twattila.include' }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $faultRoot = Join-Path $Out 'fault_src'
  if (Test-Path -LiteralPath $faultRoot) { Remove-Item -LiteralPath $faultRoot -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force -Path (Join-Path $faultRoot 'src\games\twattila') | Out-Null
  Set-Location -LiteralPath $Out
  if ($Fault -ne 0) {
    $bind = "  if (!BindFogShadows(native)) return {};`n"
    $from, $to = @(
      @("  if (!internal::host.fog_numbers.empty()) {`n", "  {`n"),
      @("  }`n$bind", "    if (!BindFogShadows(native)) return {};`n  }`n"),
      @('constants = {lighting.Get(), fog.Get(), objects.constants.Get()};', 'constants = {fog.Get(), lighting.Get(), objects.constants.Get()};'),
      @('if (wanted && runtime.fog_numbers_frame != runtime.frame && ', 'if (wanted && '))[$Fault - 1]
    $text = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\rt_scene.hpp')).Replace("`r`n", "`n")
    if ($text.Split([string[]]@($from), [StringSplitOptions]::None).Count -ne 2) { throw "-Fault ${Fault}: its line is not in rt_scene.hpp once" }
    $text = $text.Replace($from, $to).Replace('#include "./', '#include "src/games/twattila/').Replace('#include "../../', '#include "src/')
    [IO.File]::WriteAllText((Join-Path $faultRoot 'src\games\twattila\rt_scene.hpp'), $text)
  }
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations "/I$faultRoot" /I $repairRoot "/I$Embed" /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" (Join-Path $PSScriptRoot 'draw.cpp') /Fe:battle_fog_draw.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
    ForEach-Object { "$_" } | Out-File (Join-Path $Out 'compile.log') -Encoding utf8
  $compiled = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($compiled -ne 0) {
    Select-String -LiteralPath (Join-Path $Out 'compile.log') -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw 'battle fog draw test compile failed (compile.log)'
  }
}
if ($Step -eq 'build') { return }
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_battle_fog draw' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
}
try {
  Invoke-Fault "-Fault $Fault" { & (Join-Path $Out 'battle_fog_draw.exe') } -IsFault ($Fault -ne 0) `
      -OtherVerdict { param($code, $lines) $Fault -eq 2 -and $code -eq 3 -and @($lines -like "FAIL: the fog draw's callback*").Count -ne 0 }  # its own watch ends the hang
  if ($LASTEXITCODE -ne 0) { throw "battle fog draw test failed ($LASTEXITCODE)" }
} finally {
  if (-not $NoLock) { Exit-GpuLock -Record $record }
}
