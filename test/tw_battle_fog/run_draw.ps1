# The battle fog's numbers at the game's fog draw (draw.cpp, R-2417 part B, piece N). amd64, on the card (one small compute
# pass, a small shared ticket). Needs build\twattila.include (a renodx-twattila.addon64 build; -Embed: another tree's).
# -Fault <n>: a planted fault in a copy of rt_scene.hpp or rt_core.hpp (never in src), the run must fail: 1 the host's test left out; 2 the
# lock held over BindFogShadows; 3 the game's two buffers in each other's place; 4 every fog draw of a frame writes;
# 5 real torches do not ask for them. The fog's cube: 6 the Light Bounce does not ask for it; 7 the side of an older frame's
# reflection pass; 8 a smaller cube refused; 9 the row does not hold it back; 10 the reflections' own slices; 11 its code made with the
# reflections alone; 12 it is copied at the fog's draw alone, not with the sky's; 13 there in every frame too; 14 not there when it is a new one;
# 15 with the sky's though the fog was drawn long ago.
# -Step build: the compile alone (under the build queue); -Step run: the test alone, compiled before; all: both.
# -NoLock: the caller holds the ticket.
param([string]$Out = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_battle_fog_draw'),
      [string]$Embed = '', [ValidateRange(0, 15)][int]$Fault = 0, [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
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
      @('if (wanted && runtime.fog_numbers_frame != runtime.frame && ', 'if (wanted && '),
      @('runtime.settings.reflection_fog) || internal::TorchReal()', 'runtime.settings.reflection_fog)'),
      @('((runtime.settings.reflections || runtime.settings.light_bounce) && runtime.settings.reflection_fog)', '(runtime.settings.reflections && runtime.settings.reflection_fog)'),
      @('? runtime.environment_side : BATTLE_SKY_SIDE);', '? runtime.environment_side : std::max(runtime.environment_side, 1u));'),
      @('(objects.fog_sky_side < side || objects.fog_sky_side % side == 0)', 'objects.fog_sky_side % side == 0'),
      @('if (runtime.settings.reflection_fog && sky && bridge.options.fog_sky', 'if (sky && bridge.options.fog_sky'),
      @('{side, objects.fog_sky_side, 6, 1}', '{side, objects.fog_sky_side, 0, 1}'),
      @('if (runtime.settings.reflection_fog && !objects.environment_copy_shader', 'if (runtime.settings.reflections && !objects.environment_copy_shader'),
      @('if (fog_drawn && bridge.options.fog_sky && objects.fog_sky_faces) {', 'if (false) {'),
      @('if (new_cube || runtime.fog_sky_frame != runtime.frame) {', 'if (true) {'),
      @('if (new_cube || runtime.fog_sky_frame != runtime.frame) {', 'if (runtime.fog_sky_frame != runtime.frame) {'),
      @('const bool fog_drawn = runtime.settings.reflection_fog && runtime.fog_sky_drawn_frame + 1 >= runtime.frame;', 'const bool fog_drawn = runtime.settings.reflection_fog;'))[$Fault - 1]
    # Copies of both: rt_scene.hpp includes rt_core.hpp, and no other file here does.
    $found = 0
    foreach ($name in 'rt_core.hpp', 'rt_scene.hpp') {
      $text = [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\twattila\$name")).Replace("`r`n", "`n")
      $found += $text.Split([string[]]@($from), [StringSplitOptions]::None).Count - 1
      $text = $text.Replace($from, $to).Replace('#include "./', '#include "src/games/twattila/').Replace('#include "../../../', '#include "').Replace('#include "../../', '#include "src/')
      [IO.File]::WriteAllText((Join-Path $faultRoot "src\games\twattila\$name"), $text)
    }
    if ($found -ne 1) { throw "-Fault ${Fault}: its line is found $found times in rt_core.hpp and rt_scene.hpp (want 1)" }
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
  & (Join-Path $Out 'battle_fog_draw.exe')
  if ($LASTEXITCODE -ne 0) { throw "battle fog draw test failed ($LASTEXITCODE)" }
} finally {
  if (-not $NoLock) { Exit-GpuLock -Record $record }
}
