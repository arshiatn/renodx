# The sky at infinity in DLSS's motion and in our TAA (tests.cpp: the bars and their planted faults), at 3840 x 2160 on the graphics card.
# First, without the card: the games that include Attila's two files stay without it: each one's shader has the bytes of itself with
# TW_AA_SKY_AT_INFINITY at 0, Attila's do not; planted: Rome II's without its line must be found.
# -Recordings: the folder with the recorded frames (rec_dump_*; frames.py names those it reads, and only reads them).
# -Step build: the bytes, the program and its dry run, under the caller's build slot (lab\build_lock.py run -- this); run: the frames and
# the card, under a shared ticket of tools\tw's GPU lock (-NoLock: the caller holds it); all: both.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Recordings = 'D:\RenoDX_archive\recordings', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sky_motion') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'sky_motion.exe'
$twattila = Join-Path $repairRoot 'src\games\twattila'

if ($Step -ne 'run') {
  $fxc = Join-Path $repairRoot 'bin\fxc.exe'
  $line = '#define TW_AA_SKY_AT_INFINITY 0'
  # The shader's bytes as text (CMakeLists.txt's flags).
  function Get-ShaderBytes([string]$File, [string[]]$More = @()) {
    $out = Join-Path $OutDir 'bytes.cso'
    if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out -Force }
    & $fxc $File -T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec @More /nologo /O3 /Qstrip_reflect -E main -Fo $out | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$File does not compile" }
    [Convert]::ToBase64String([IO.File]::ReadAllBytes($out))
  }
  $files = @(Get-ChildItem -Path (Join-Path $repairRoot 'src\games\*\*.cs_5_0.hlsl') -File | Where-Object { $_.Name -match '^aa_(dlaa_prepare|taa_resolve|scene_prepare)' })
  $wrong = @()
  foreach ($file in $files) {
    $attila = $file.DirectoryName -eq $twattila
    $off = (Get-ShaderBytes $file.FullName) -eq (Get-ShaderBytes $file.FullName @('/D', 'TW_AA_SKY_AT_INFINITY=0'))
    if ($off -eq $attila) { $wrong += $file.FullName.Substring($repairRoot.Length + 1) }
  }
  $plain = Join-Path $repairRoot 'src\games\twrome2\aa_dlaa_prepare.cs_5_0.hlsl'
  $planted = Join-Path $OutDir 'planted.cs_5_0.hlsl'
  $text = [IO.File]::ReadAllText($plain)
  if (-not $text.Contains($line)) { throw 'the planted fault''s text is not there' }
  [IO.File]::WriteAllText($planted, $text.Replace($line, '//').Replace('../twattila/', $twattila.Replace('\', '/') + '/'))
  if ((Get-ShaderBytes $planted) -eq (Get-ShaderBytes $plain)) { $wrong += 'the planted fault (Rome II without its line) was not found' }
  if ($files.Count -lt 27 -or $wrong.Count) { throw "SKY MOTION: bytes FAILED ($($files.Count) shaders): $($wrong -join ', ')" }
  "bytes: $($files.Count) shaders, the switch on in Attila's alone, the planted fault found"

  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'SKY MOTION: did not build' }
  & $exe $twattila dry
  if ($LASTEXITCODE -ne 0) { throw 'SKY MOTION: the dry run failed' }
}
if ($Step -eq 'build') { return }
$frames = Join-Path $OutDir 'frames'
& python -I -X utf8 (Join-Path $PSScriptRoot 'frames.py') $Recordings $frames
if ($LASTEXITCODE -ne 0) { throw 'SKY MOTION: the recorded frames were not read' }
Invoke-OnCard $exe @($twattila, (Join-Path $frames 'frames.txt')) -Minutes 6 -VramGb 4 -RamGb 4 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "SKY MOTION: failed (exit $LASTEXITCODE)" }
