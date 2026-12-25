# When the add-on's Direct3D 11 objects are asked for and let go of (tests.cpp), on the graphics card, amd64. -Include: a
# renodx-twattila.addon64 build's folder (the embedded shaders). -Faults: also against copies of the headers with the faults below
# planted, those of one set together (OutDir\<set>): every row named there must FAIL, and no other. -BuildOnly / -RunOnly: one half
# (a build slot is not held while the run waits for its card ticket).
param([string]$Include = '', [string]$OutDir = '', [switch]$Faults, [switch]$BuildOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Include) { $Include = Join-Path $root 'build\twattila.include' }
if (-not $OutDir) { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_object_lives\$(Split-Path -Leaf $root)" }
$external = Join-Path $root 'external'
$again = 'what was refused is asked for again after 60 frames, then 120, one line'
$features = 'anti-aliasing', "anti-aliasing's depth", 'AO filter', 'Light Bounce', 'screen-space shadows', "reflections' pyramid", "reflections' hit target", "reflections' resolve",
            'half-size particles', "half-size particles' edges", "half-size particles' history", 'late light', "late light's water", "smoke's map", "smoke's light", "smoke's light on water"
$planted = @(
  # A feature that does not wait.
  @{ File = 'anti_aliasing.hpp'; Old = '    if (objects.again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("anti-aliasing: $again") }
  @{ File = 'anti_aliasing.hpp'; Old = '(!objects.depth_srv && !objects.depth_again.Waits(runtime.frame))'; New = '!objects.depth_srv'; Rows = @("anti-aliasing's depth: $again") }
  @{ File = 'ao_filter.hpp'; Old = '    if (objects.again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("AO filter: $again") }
  @{ File = 'ao_filter.hpp'; Old = '      objects.history = {};'; New = ''; Rows = @('AO filter: nothing half made stays') }
  @{ File = 'light_bounce.hpp'; Old = '    if (objects.again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("Light Bounce: $again") }
  @{ File = 'screen_space_shadows.hpp'; Old = '    if (objects.again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("screen-space shadows: $again") }
  @{ File = 'ssr_hiz.hpp'; Old = '    if (objects.again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("reflections' pyramid: $again") }
  @{ File = 'ssr_hiz.hpp'; Old = '    if (objects.hit_again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("reflections' hit target: $again") }
  @{ File = 'ssr_hiz.hpp'; Old = '    if (objects.target_again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("reflections' resolve: $again") }
  @{ File = 'ssr_hiz.hpp'; Old = "    release();`n  }`n  return made;"; New = "  }`n  return made;"; Rows = @("reflections' resolve: nothing half made stays") }
  @{ File = 'particle_layer.hpp'; Old = '    if (objects.again.Waits(runtime.frame)) return false;'; New = ''; Rows = @("half-size particles: $again") }
  @{ File = 'particle_layer.hpp'; Old = ' && !objects.edges_again.Waits(runtime.frame)) {'; New = ') {'; Rows = @("half-size particles' edges: $again") }
  @{ File = 'particle_history.hpp'; Old = '    if (history->again.Waits(frame)) return {};'; New = ''; Rows = @("half-size particles' history: $again") }
  @{ File = 'late_light.hpp'; Old = '    if (objects.again.Waits(frame.number)) return false;'; New = ''; Rows = @("late light: $again") }
  @{ File = 'late_light.hpp'; Old = '    if (own.again.Waits(frame.number)) return false;'; New = ''; Rows = @("late light's water: $again") }
  @{ File = 'smoke_map.hpp'; Old = '    if (objects.map_again.Waits(runtime.frame)) return nullptr;'; New = ''; Rows = @("smoke's map: $again") }
  @{ File = 'smoke_map.hpp'; Old = '    if (objects.shade_again.Waits(runtime.frame)) return nullptr;'; New = ''; Rows = @("smoke's light: $again") }
  @{ File = 'smoke_map.hpp'; Old = '    if (objects.late_again.Waits(runtime.frame)) return nullptr;'; New = ''; Rows = @("smoke's light on water: $again") }
  @{ File = 'rt_core.hpp'; Old = "    internal::ForgetScene();`n    hit_textures::pages.Reset();`n    runtime.objects = {};"; New = "    internal::ForgetScene();`n    runtime.objects = {};"; Rows = @("rays off for 15 s: the cut-out textures' pages with it") }
  @{ File = 'rt_core.hpp'; Old = "  internal::ForgetScene();`n  internal::runtime.objects = {};`n  internal::runtime.batch_draws.clear();"; New = '  internal::runtime.batch_draws.clear();'; Rows = @('the unload waits for a cluster set still being made and lets the meshes go', "the unload lets the scene's objects on the living device go") }
  # The wait itself: none, and never over.
  @{ Set = 'faults_no_wait'; File = 'ask_again.hpp'; Old = '60u <<'; New = '0u <<'; Rows = @($features | ForEach-Object { "$_`: $again" }) }
  @{ Set = 'faults_never'; File = 'ask_again.hpp'; Old = 'return failures != 0 && frame < at;'; New = 'return failures != 0;'; Rows = @($features | ForEach-Object { "$_`: $again" }) }
)
$sets = @($planted | ForEach-Object { if ($_.Set) { $_.Set } else { 'faults' } } | Select-Object -Unique)
function Build([string]$Folder, [string[]]$First) {
  New-Item -ItemType Directory -Force -Path $Folder | Out-Null
  Set-Location -LiteralPath $Folder
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @First /I $root /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:object_lives.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Object lives test compile failed' }
}
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Build $OutDir @()
  if ($Faults) {
    foreach ($set in $sets) {
      $tree = Join-Path $OutDir "$set\tree"
      if (Test-Path -LiteralPath $tree) { Remove-Item -Recurse -Force -LiteralPath $tree }
      New-Item -ItemType Directory -Force -Path "$tree\src\games" | Out-Null
      Copy-Item -Recurse -LiteralPath "$root\src\utils", "$root\src\mods", "$root\src\templates" -Destination "$tree\src"
      # The folders its headers read beside them.
      Copy-Item -Recurse -LiteralPath "$root\src\games\twattila", "$root\src\games\twrome2", "$root\src\games\talesofarise_dlss" -Destination "$tree\src\games"
      foreach ($fault in @($planted | Where-Object { ($set -eq 'faults' -and -not $_.Set) -or $_.Set -eq $set })) {
        $path = Join-Path $tree "src\games\twattila\$($fault.File)"
        $text = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
        $parts = $text.Split([string[]]@($fault.Old), [StringSplitOptions]::None)
        if ($parts.Count -ne 2) { throw "The fault's text is there $($parts.Count - 1) times: $($fault.File): $($fault.Old)" }
        [IO.File]::WriteAllText($path, $parts[0] + $fault.New + $parts[1])
      }
      Build (Join-Path $OutDir $set) @('/I', $tree)
    }
  }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $OutDir 'object_lives.exe') -Minutes 3 -VramGb 2 -RamGb 1
if ($LASTEXITCODE -ne 0) { throw 'Object lives test failed' }
if ($Faults) {
  $bad = 0
  foreach ($set in $sets) {
    $said = @(Invoke-OnCard (Join-Path $OutDir "$set\object_lives.exe") -Minutes 3 -VramGb 2 -RamGb 1)
    $failed = @($said | Where-Object { "$_".StartsWith('FAIL: ') } | ForEach-Object { "$_".Substring(6) })
    $wanted = @($planted | Where-Object { ($set -eq 'faults' -and -not $_.Set) -or $_.Set -eq $set } | ForEach-Object { $_.Rows })
    $wanted | ForEach-Object { "planted, $set`: $_`: $(if ($failed -contains $_) { 'caught' } else { 'NOT CAUGHT' })" }
    $others = @($failed | Where-Object { $wanted -notcontains $_ })
    $others | ForEach-Object { "failed without a fault of its own, $set`: $_" }
    $bad += @($wanted | Where-Object { $failed -notcontains $_ }).Count + $others.Count
  }
  if ($bad) { throw 'Object lives test: a planted fault was not caught, or another row failed' }
}
# The last planted run's own exit code is no failure of this test.
$global:LASTEXITCODE = 0
