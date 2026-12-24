# Rome II with the upscaler before the tone mapper: the add-on's texts (R1, static) and its passes behind the tone mapper on the
# graphics card (tests.cpp: R2, R2b, R6, R7). R3, R4 and R5 (the exposure, the frame's order, "After, Linear") are tw_before_tonemap's.
# -Before: the revision before the change, whose hdr_to_screen and depth of field shaders are the reference. -OutDir: the program
# and the compiled shaders. -GameShaders: the game's own csos (the god rays' mask and blurs).
# -Step build: the program and the shaders (inside build_lock.py run -- this); -Step run: the card, one shared ticket.
param([string]$Before = 'a5971b9c0', [string]$OutDir = '', [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twrome2_pack\cso',
      [string]$Lock = '', [switch]$NoLock, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_rome2_before_tm') (Split-Path -Leaf $root) }
$exe = Join-Path $OutDir 'rome2_before_tm.exe'
$csos = Join-Path $OutDir 'csos'

# R1: the table, its slots and format, the late draws, the row and its default, what the frame is after the tone mapper, the order.
$addon = [IO.File]::ReadAllText((Join-Path $root 'src\games\twrome2\addon.cpp')).Replace("`r`n", "`n")
foreach ($form in @('{.shader_hash = 0xAD818F92, .scene_slot = 0},', '{.shader_hash = 0xEE1DA45C, .scene_slot = 1, .tone_mapper = true, .points_slot = 0},',
                    '{.shader_hash = 0x32F67EF7, .scene_slot = 0, .tone_mapper = true, .constant_points = true},',
                    '{.shader_hash = 0x682B15ED, .scene_slot = 0, .tone_mapper = true, .constant_points = true},',
                    'SCENE_POINTS_SHADERS = {0x60373D72};', '.exposure_shader = __exposure,', '.late_draws = SCENE_LATE_DRAWS,',
                    '.tone_mapper_format = DXGI_FORMAT_R11G11B10_FLOAT});', 'AaSliders aa_sliders = {.dlss_input = 0.f};', '.has_dlss_input = true,',
                    'aa_settings.encoded_frame = true;')) {
  if (([regex]::Matches($addon, [regex]::Escape($form))).Count -ne 1) { throw "R1: not there exactly once: $form" }
}
$late = [regex]::Match($addon, '(?s)SCENE_LATE_DRAWS = \{(.*?)\};').Groups[1].Value
$lateHashes = @([regex]::Matches($late, '0x[0-9A-F]{8}') | ForEach-Object { $_.Value } | Sort-Object)
$wanted = @('0x8466C20C', '0x6C744732', '0x30C1FF16', '0x04DCC8C4', '0x082B927B', '0x151B66CB', '0x8B2DA6D2', '0x92574657', '0xBE32C366', '0xA7CDABD6' | Sort-Object)
if (($lateHashes -join ' ') -ne ($wanted -join ' ')) { throw "R1: the late draws are $($lateHashes -join ' ')" }
if ($addon.Contains('aa_settings.linear_frame')) { throw 'R1: Rome II''s After place is encoded, linear_frame must stay off' }
$readers = $addon.IndexOf('twattila::anti_aliasing::InstallSceneReaders(')
$last = $addon.LastIndexOf('twattila::device_loss::InstallLast();')
if ($readers -lt 0 -or $last -lt $readers) { throw 'R1: InstallSceneReaders is not before device_loss::InstallLast' }
$between = $addon.Substring($readers, $last - $readers)
foreach ($hook in 'renodx::mods::shader::Use(DLL_PROCESS_ATTACH', 'twattila::anti_aliasing::Install(', 'twattila::rt_scene::Install(', 'twattila::light_bounce::Install(',
                  'twattila::screen_space_shadows::Install(') {
  $at = $addon.IndexOf($hook)
  if ($at -lt 0 -or $at -gt $readers) { throw "R1: InstallSceneReaders does not come after $hook" }
}
if ($between -match 'command_action::Register|::Install[A-Z]\w*\([^{]') { throw 'R1: a hook is registered behind InstallSceneReaders' }
'R1: the add-on''s table, row and order: ok'

if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$PSScriptRoot\tests.cpp" `
    "/Fe:$exe" /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tests.cpp did not build' }
  # The shaders before the change, from git.
  $beforeRoot = Join-Path $OutDir 'before'
  New-Item -ItemType Directory -Force -Path $beforeRoot | Out-Null
  & git -C $root archive --format=tar -o (Join-Path $OutDir 'before.tar') $Before src/games/twrome2 src/games/twattila src/shaders
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  # Windows' own: Git's tar, first in a bash's PATH, takes C: for a host.
  & "$env:SystemRoot\System32\tar.exe" -xf (Join-Path $OutDir 'before.tar') -C $beforeRoot
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  Remove-Item -LiteralPath (Join-Path $OutDir 'before.tar')
  & $exe compile $beforeRoot $root $csos
  if ($LASTEXITCODE -ne 0) { throw 'a shader did not compile' }
  if ($Step -eq 'build') { 'ROME II BEHIND THE TONE MAPPER: BUILT'; return }
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rome2_before_tm (GPU)' -Kind shared -NeedVramGb 2 -NeedRamGb 2 -SettleS 0 -Lock $Lock
}
try {
  & $exe run $csos $GameShaders $root | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
if ($code -ne 0) { throw 'ROME II BEHIND THE TONE MAPPER: failed' }
