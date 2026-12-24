# When the add-on's Direct3D 11 objects are asked for and let go of (tests.cpp), on the graphics card, amd64. -Include: a
# renodx-twattila.addon64 build's folder (the embedded shaders). -Faults: also against copies of the headers with the faults below
# planted together (OutDir\faults): every row named there must FAIL, and no other. -BuildOnly / -RunOnly: one half (a build slot is
# not held while the run waits for its card ticket).
param([string]$Include = '', [string]$OutDir = '', [switch]$Faults, [switch]$BuildOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Include) { $Include = Join-Path $root 'build\twattila.include' }
if (-not $OutDir) { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_object_lives\$(Split-Path -Leaf $root)" }
$external = Join-Path $root 'external'
$once = 'a refused size is asked for once, one line'
$planted = @(
  @{ File = 'anti_aliasing.hpp'; Old = 'objects.method == method) return objects.result != nullptr;'; New = 'objects.method == method && objects.result) return true;'; Rows = @("anti-aliasing: $once") }
  @{ File = 'ao_filter.hpp'; Old = 'objects.scale == scale) return objects.output.texture != nullptr;'; New = 'objects.scale == scale && objects.output.texture) return true;'; Rows = @("AO filter: $once") }
  @{ File = 'ao_filter.hpp'; Old = '      objects.history = {};'; New = ''; Rows = @('AO filter: nothing half made stays') }
  @{ File = 'light_bounce.hpp'; Old = '    return objects.light_copy != nullptr;'; New = '    if (objects.light_copy) return true;'; Rows = @("Light Bounce: $once") }
  @{ File = 'screen_space_shadows.hpp'; Old = 'objects.height == height) return objects.soft_srv != nullptr;'; New = 'objects.height == height && objects.soft_srv) return true;'; Rows = @("screen-space shadows: $once") }
  @{ File = 'ssr_hiz.hpp'; Old = 'objects.height == height) return objects.pyramid != nullptr;'; New = 'objects.height == height && objects.pyramid) return true;'; Rows = @("reflections' pyramid: $once") }
  @{ File = 'ssr_hiz.hpp'; Old = 'objects.hit_height == height) return objects.hit_rtv != nullptr;'; New = 'objects.hit_height == height && objects.hit_rtv) return true;'; Rows = @("reflections' hit target: $once") }
  @{ File = 'ssr_hiz.hpp'; Old = '    return objects.result != nullptr;'; New = '    if (objects.result) return true;'; Rows = @("reflections' resolve: $once") }
  @{ File = 'ssr_hiz.hpp'; Old = "    release();`n  }`n  return made;"; New = "  }`n  return made;"; Rows = @("reflections' resolve: nothing half made stays") }
  @{ File = 'rt_core.hpp'; Old = "    internal::ForgetScene();`n    hit_textures::pages.Reset();`n    runtime.objects = {};"; New = "    internal::ForgetScene();`n    runtime.objects = {};"; Rows = @("rays off for 15 s: the cut-out textures' pages with it") }
  @{ File = 'rt_core.hpp'; Old = "  internal::ForgetScene();`n  internal::runtime.objects = {};`n}"; New = '}'; Rows = @('the unload waits for a cluster set still being made and lets the meshes go', "the unload lets the scene's objects on the living device go") }
)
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
    $tree = Join-Path $OutDir 'faults\tree'
    if (Test-Path -LiteralPath $tree) { Remove-Item -Recurse -Force -LiteralPath $tree }
    New-Item -ItemType Directory -Force -Path "$tree\src\games" | Out-Null
    Copy-Item -Recurse -LiteralPath "$root\src\utils", "$root\src\mods", "$root\src\templates" -Destination "$tree\src"
    # The folders its headers read beside them.
    Copy-Item -Recurse -LiteralPath "$root\src\games\twattila", "$root\src\games\twrome2", "$root\src\games\talesofarise_dlss" -Destination "$tree\src\games"
    foreach ($fault in $planted) {
      $path = Join-Path $tree "src\games\twattila\$($fault.File)"
      $text = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
      $parts = $text.Split([string[]]@($fault.Old), [StringSplitOptions]::None)
      if ($parts.Count -ne 2) { throw "The fault's text is there $($parts.Count - 1) times: $($fault.File): $($fault.Old)" }
      [IO.File]::WriteAllText($path, $parts[0] + $fault.New + $parts[1])
    }
    Build (Join-Path $OutDir 'faults') @('/I', $tree)
  }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $OutDir 'object_lives.exe') -Minutes 3 -VramGb 2 -RamGb 1
if ($LASTEXITCODE -ne 0) { throw 'Object lives test failed' }
if ($Faults) {
  $said = @(Invoke-OnCard (Join-Path $OutDir 'faults\object_lives.exe') -Minutes 3 -VramGb 2 -RamGb 1)
  $failed = @($said | Where-Object { "$_".StartsWith('FAIL: ') } | ForEach-Object { "$_".Substring(6) })
  $wanted = @($planted | ForEach-Object { $_.Rows })
  $wanted | ForEach-Object { "planted: $_`: $(if ($failed -contains $_) { 'caught' } else { 'NOT CAUGHT' })" }
  $others = @($failed | Where-Object { $wanted -notcontains $_ })
  $others | ForEach-Object { "failed without a fault of its own: $_" }
  if (@($wanted | Where-Object { $failed -notcontains $_ }).Count -or $others.Count) { throw 'Object lives test: a planted fault was not caught, or another row failed' }
}
