# Faster Torch Light (tests.cpp: what, the bars), on the graphics card.
# -Step build: compiled alone, through the build queue; run: what is built, a ticket of the GPU lock each (-NoLock: the caller holds it):
# the small scenes (a few seconds) and each of -Frames ("draws" frames of the pass dump, as one text "<folder>,<folder>"; about a minute
# a frame at 4K).
# -Include: the add-on's built shader headers (by default this tree's build\twattila.include).
param([string]$Include = '', [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string[]]$Frames = @(), [double]$Minutes = 4,
      [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$Frames = @($Frames -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_torch_body' }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'torch_body.exe'
$shader = @('--shader', (Join-Path $repairRoot 'src\games\twattila\torch_body.vs_4_0.hlsl'))
if ($Step -ne 'run') {
  if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\torch_body.h'))) { throw "missing $Include\embed\torch_body.h: build the add-on first, or -Include" }
  $external = Join-Path $repairRoot 'external'
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 /DBEND_SSS_RACE_SLOTS=16 -Wno-deprecated-declarations -Wno-unused-function /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" /I "$external\json\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF `
    advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib "$external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'tw_torch_body did not build' }
}
if ($Step -eq 'build') { return }
$failed = 0
Invoke-OnCard $exe ($shader + '--small') -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
$failed += [int]($LASTEXITCODE -ne 0)
foreach ($frame in $Frames) {
  Invoke-OnCard $exe ($shader + @('--frame', $frame)) -Minutes $Minutes -VramGb 8 -RamGb 5 -NoLock:$NoLock
  $failed += [int]($LASTEXITCODE -ne 0)
}
if ($failed -ne 0) { throw "tw_torch_body failed ($failed of $(1 + $Frames.Count) runs)" }
"TW TORCH BODY: PASS ($(1 + $Frames.Count) runs)"
