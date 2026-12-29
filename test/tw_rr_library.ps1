# Dot-sourced by the run.ps1 of the tests of NVIDIA's Ray Reconstruction library alone (tw_rr_library.hpp): tw_rr_forget, tw_rr_shine_factor.

$rrRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path

# Test programs only in the maintainer's excluded folder, one a worktree.
function Get-RrFolder([string]$Name, [string]$Out) {
  if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\$Name") (Split-Path -Leaf $rrRoot) }
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  (Resolve-Path -LiteralPath $Out).Path
}

# The test's shader (pattern.hlsl) and its program.
function Build-RrTest([string]$Folder, [string]$Program, [string]$Bin, [string]$Out) {
  if ($Bin -eq '') { $Bin = Join-Path $rrRoot 'bin' }
  & (Join-Path $Bin 'fxc.exe') /nologo /T cs_5_0 /E main /O3 /WX /Fh (Join-Path $Out 'pattern.h') /Vn RR_PATTERN (Join-Path $Folder 'pattern.hlsl') | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "$Program`: pattern.hlsl compile failed" }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Push-Location $Out
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $Out "/I$rrRoot" "/I$rrRoot\external\reshade" `
      "/I$rrRoot\external\DLSS\include" "/I$rrRoot\external\frozen\include" "/I$rrRoot\external\gtl\include" (Join-Path $Folder 'tests.cpp') "/Fe:$Program.exe" "/Fo:$Program.obj" `
      /link /OPT:REF /OPT:ICF "$rrRoot\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib" d3d12.lib d3d11.lib dxgi.lib dxguid.lib version.lib user32.lib advapi32.lib shell32.lib
    if ($LASTEXITCODE -ne 0) { throw "$Program`: compile failed" }
  } finally {
    Pop-Location
  }
}

# The judge without the card; with -Real the arms on it, or a planted fault that must be red, or the debug layer's few frames.
function Invoke-RrTest([string]$Program, [string]$Out, [string]$Real, [string]$Fault, [bool]$Layer, [double]$Minutes, [double]$RamGb, [string]$What = 'run') {
  $exe = Join-Path $Out "$Program.exe"
  if ($Real -eq '') {
    if ($Fault -ne '' -or $Layer) { throw 'only with -Real <the folder of nvngx_dlssd.dll>' }
    & $exe judge
    if ($LASTEXITCODE -ne 0) { throw "$Program`: the judge failed" }
    return
  }
  $Real = (Resolve-Path -LiteralPath $Real).Path
  . (Join-Path $PSScriptRoot 'tw_run_on_card.ps1')
  if ($Layer) {
    Invoke-OnCard $exe -Arguments 'layer', $Real -Minutes 1 -VramGb 4 -RamGb 1
    if ($LASTEXITCODE -ne 0) { throw "$Program`: the debug layer's frames failed" }
    return
  }
  $arguments = @($What, $Real, $Out) + @($Fault | Where-Object { $_ })
  $lines = @(Invoke-OnCard $exe -Arguments $arguments -Minutes $Minutes -VramGb 4 -RamGb $RamGb)
  $code = $LASTEXITCODE
  $lines
  $lines | Set-Content -LiteralPath (Join-Path $Out "$Program$(if ($What -ne 'run') { "_$What" })$(if ($Fault) { "_$Fault" }).txt") -Encoding utf8
  if ($Fault -eq '') {
    if ($code -ne 0) { throw "$Program`: exit $code" }
  } elseif ($code -ne 1) {
    throw "$Program`: the planted fault '$Fault' was not seen (exit $code)"
  } else {
    "$Program`: the planted fault '$Fault' is seen"
    $global:LASTEXITCODE = 0
  }
}
