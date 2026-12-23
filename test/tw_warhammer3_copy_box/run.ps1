# Warhammer III's copy of the finished frame with a source box (tests.cpp), x64, on the GPU under a shared ticket of
# tools/tw's GPU lock. -Generated: the add-on's shader headers (default build\twwarhammer3.include: build the
# twwarhammer3 target first). -OutDir: where the exe is built and run. -Phase: build and run apart. -Addon: a folder
# searched first for src\games\twwarhammer3\addon.cpp (a control with the old handler).
param([string]$Generated = '', [string]$OutDir = '', [ValidateSet('both', 'build', 'run')][string]$Phase = 'both', [string]$Addon = '')
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Generated) { $Generated = Join-Path $repo 'build\twwarhammer3.include' }
if (-not $OutDir) { $OutDir = Join-Path $repo 'build\tw_warhammer3_copy_box' }
$exe = Join-Path $OutDir 'copy_box.exe'
if ($Phase -ne 'run') {
  if (-not (Test-Path -LiteralPath (Join-Path $Generated 'embed\shaders.h'))) { throw "No $Generated\embed\shaders.h: build the twwarhammer3 target first" }
  New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $includes = @("/I$repo", "/I$repo\src\games\twwarhammer3", "/I$Generated")
  if ($Addon) { $includes = @("/I$Addon") + $includes }
  foreach ($library in 'Detours\include', 'json\include', 'frozen\include', 'gtl\include', 'DLSS\include', 'Streamline\include', 'reshade', 'reshade\include') {
    $includes += "/I$repo\external\$library"
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O1 /MT /bigobj /DNOMINMAX /DWIN32=1 /w `
      @includes (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$OutDir\copy_box.obj" "/Fe$exe" /link /OPT:REF /OPT:ICF d3d11.lib d3d12.lib dxgi.lib dxguid.lib `
      d3dcompiler.lib user32.lib advapi32.lib ole32.lib shell32.lib version.lib "$repo\external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'compile failed' }
}
if ($Phase -eq 'build') { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_warhammer3_copy_box (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
try {
  & $exe
  if ($LASTEXITCODE -ne 0) { throw "tw_warhammer3_copy_box failed (exit $LASTEXITCODE)" }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
