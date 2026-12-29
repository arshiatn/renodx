# Today's screen-space reflections in recorded whole frames, and their pictures (tests.cpp: the arms, the bars), on the graphics card.
# -Step build: compiled alone, through the build queue; run: what is built, one shared ticket of the GPU lock a frame (-NoLock: the caller holds it).
# -Source: the source tree whose add-on is put in (by default this one): two trees, two pictures of one frame. Needs its shader headers
# (ninja twattila-shaders). -Frames: "draws" frames of the pass dump, as one text "<name>=<folder>,<name>=<folder>"; -Arms: those of tests.cpp;
# -Pictures: the folder for <name><-Suffix>.rgba16f.
param([string]$Source = '', [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Frames = '',
      [string]$Arms = 'recording,planted,left_out,game,black,ours', [string]$Pictures = '', [string]$Suffix = '', [double]$Minutes = 25, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Source -eq '') { $Source = $repairRoot }
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools "testbin\tw_frame_pictures\$(Split-Path -Leaf $Source)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'frame_pictures.exe'
if ($Step -ne 'run') {
  $include = Join-Path $Source 'build\twattila.include'
  if (-not (Test-Path -LiteralPath (Join-Path $include 'embed\shaders.h'))) { throw "missing $include\embed\shaders.h: build that tree's shaders first" }
  $external = Join-Path $Source 'external'
  $nvapi = Join-Path $Source 'build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  # RENODX_TW_TRACED_GI_FORM: as the 64-bit add-on.
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 /DBEND_SSS_RACE_SLOTS=16 /DRENODX_TW_TRACED_GI_FORM -Wno-deprecated-declarations -Wno-unused-function /I $Source /I $include /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" /I "$external\json\include" /I $nvapi "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF `
    advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib (Join-Path $nvapi 'amd64\nvapi64.lib') "$external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'tw_frame_pictures did not build' }
}
if ($Step -eq 'build') { return }
$failed = 0
$asked = @($Frames -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($asked.Count -eq 0) { throw 'no -Frames' }
foreach ($frame in $asked) {
  $name, $folder = $frame -split '=', 2
  $arguments = @('--frame', $folder, '--arms', $Arms)
  if ($Pictures -ne '') {
    New-Item -ItemType Directory -Force -Path $Pictures | Out-Null
    $arguments += @('--out', $Pictures, '--name', "$name$Suffix.rgba16f")
  }
  Invoke-OnCard $exe $arguments -Minutes $Minutes -VramGb 8 -RamGb 5 -NoLock:$NoLock
  $failed += [int]($LASTEXITCODE -ne 0)
}
if ($failed -ne 0) { throw "tw_frame_pictures failed ($failed of $($asked.Count) frames)" }
"TW FRAME PICTURES: PASS ($($asked.Count) frames)"
