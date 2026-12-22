# The ray tracing core's bindings, lists, locks and rows (tests.cpp: S07 of 12-19), on a D3D11 device. Needs a twattila
# build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock; -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock; -NoLock:
# the caller already holds it. Its CONTROLS (part 10): this tree's headers with one text of rt_core.hpp changed each ($Controls);
# -NoControls: without them.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Include = '', [switch]$Warp, [switch]$NoLock, [switch]$NoControls)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$triple = if ($Architecture -eq 'amd64') { 'x86_64-pc-windows-msvc' } else { 'i686-pc-windows-msvc' }
$detours = if ($Architecture -eq 'amd64') { 'lib.X64' } else { 'lib.X86' }
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_state_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$Controls = @(
  @{ Name = 'first_draw'; From = 'runtime.main_view_frame == runtime.frame && !runtime.address_space_capture) {'; To = '!runtime.address_space_capture) {' },
  @{ Name = 'chain'; From = 'runtime.main_view_frame == runtime.frame && !runtime.address_space_capture) {'; To = 'runtime.main_view_frame == runtime.frame) {' },
  @{ Name = 'cascades'; From = '!cascade_draw && !cascade_captures && host.main_view'; To = '!cascade_draw && host.main_view' },
  @{ Name = 'keep_untold'; From = 'host.scene_draw != nullptr || std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });'; To = 'host.scene_draw != nullptr;' },
  @{ Name = 'scene_draw_untold'; From = 'host.scene_draw != nullptr || std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });'; To = 'std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });' }
)
if ($NoControls) { $Controls = @() }
$twattila = Join-Path $repairRoot 'src\games\twattila'
$header = [IO.File]::ReadAllText((Join-Path $twattila 'rt_core.hpp')).Replace("`r`n", "`n")
# The tree's exe, then each control's: its own copy of the folder's headers first (rt_scene.hpp includes rt_core.hpp beside it).
foreach ($control in @(@{ Name = '' }) + $Controls) {
  $includes = @('/I', $repairRoot, '/I', $twattila, '/I', $Include, '/I', "$external\reshade", '/I', "$external\frozen\include", '/I', "$external\Detours\include", '/I', "$external\gtl\include")
  $exe = 'rt_state.exe'
  if ($control.Name) {
    if (([regex]::Matches($header, [regex]::Escape($control.From))).Count -ne 1) { throw "rt_core.hpp has no single '$($control.From)'" }
    $arm = Join-Path $testBuild $control.Name
    $changed = Join-Path $arm 'src\games\twattila'
    New-Item -ItemType Directory -Force -Path $changed | Out-Null
    Copy-Item -Path (Join-Path $twattila '*.hpp') -Destination $changed -Force
    [IO.File]::WriteAllText((Join-Path $changed 'rt_core.hpp'), $header.Replace($control.From, $control.To))
    $includes = @('/I', $arm) + $includes
    $exe = "rt_state_$($control.Name).exe"
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @includes "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$external\Detours\$detours\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "Ray tracing state test compile failed ($exe)" }
}
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
if ($Warp -or $env:RENODX_TW_TEST_WARP -eq '1') {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_state (GPU)' -Kind 'shared' -SettleS 0
}
try {
  & (Join-Path $testBuild 'rt_state.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Ray tracing state test failed' }
  foreach ($control in $Controls) {
    "CONTROL $($control.Name) (its part 10 must differ):"
    & (Join-Path $testBuild "rt_state_$($control.Name).exe") left_out control
    if ($LASTEXITCODE -ne 0) { throw "Ray tracing state control failed ($($control.Name))" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
