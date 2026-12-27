# The real helper with every option of the add-on's set on and each kind of request, on D3D12's debug layer (whole_set.cpp). amd64.
# -RealHelper: a folder with build.ps1's renodx-tw-dlaa64.exe and every runtime DLL beside it; the programs are copied there.
# -OutDir: where they are built. -Sources: another checkout whose add-on asks (its own bridge, with a helper built from it).
# -Step build (inside build_lock): the program, and the same with the planted fault in a copy of the headers. -Step run: both, one shared ticket.
# The planted fault: the add-on's specular F0 made in R10G10B10A2_UNORM, which the helper goes on viewing as R8G8B8A8_UNORM: the wrong pair of
# texture and view that a helper with a wrong view would have, without a second helper's build. The debug layer's line must be red for it.
param([string]$RealHelper = '', [Parameter(Mandatory)][string]$OutDir, [string]$Sources = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$looked = $(if ($Sources -eq '') { $root } else { (Resolve-Path -LiteralPath $Sources).Path })
$OutDir = [IO.Path]::GetFullPath($OutDir)
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B -X utf8 "$root\test\tw_bridge_textures\lists.py" $looked 'bridge_lists.h'
  if ($LASTEXITCODE -ne 0) { throw 'Whole set: the lists of the options and handles' }
  $copy = Join-Path $OutDir 'planted_src'
  foreach ($folder in 'src\games\twattila', 'src\utils', 'src\mods') {
    & robocopy (Join-Path $looked $folder) (Join-Path $copy $folder) *.hpp *.h /S /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  $header = Join-Path $copy 'src\games\twattila\dlaa_bridge.hpp'
  $text = [IO.File]::ReadAllText($header)
  $right = 'make(DXGI_FORMAT_R8G8B8A8_UNORM, &bridge.specular_f0,'
  if (([regex]::Matches($text, [regex]::Escape($right))).Count -ne 1) { throw "'$right' is not in dlaa_bridge.hpp once" }
  [IO.File]::WriteAllText($header, $text.Replace($right, 'make(DXGI_FORMAT_R10G10B10A2_UNORM, &bridge.specular_f0,'))
  foreach ($build in @{ Name = 'whole_set'; Tree = $looked }, @{ Name = 'whole_set_planted'; Tree = $copy }) {
    # /DNDEBUG as in the players' builds: an assert of the bridge's would end the program before it can say what is wrong.
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNDEBUG /DNOMINMAX /DWIN32=1 '-Wno-deprecated-declarations' `
      /I $build.Tree /I $looked /I $root /I $OutDir /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" `
      "$PSScriptRoot\whole_set.cpp" "/Fo:$($build.Name).obj" "/Fe:$($build.Name).exe" /link /OPT:REF /OPT:ICF user32.lib gdi32.lib d3d11.lib d3d12.lib dxgi.lib psapi.lib
    if ($LASTEXITCODE -ne 0) { throw "Whole set: $($build.Name) does not compile" }
  }
  Remove-Item -LiteralPath $copy -Recurse -Force
}
if ($Step -eq 'build') { return }
$folder = (Resolve-Path -LiteralPath $RealHelper).Path
# Named here, before the wait for a ticket ends in a red row.
$needed = 'renodx-tw-dlaa64.exe', 'nvngx_dlss.dll', 'nvngx_dlssd.dll', 'nvngx_dlssg.dll', 'sl.interposer.dll', 'sl.common.dll', 'sl.dlss_g.dll', 'sl.reflex.dll', 'sl.pcl.dll',
          'amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll', 'amd_fidelityfx_framegeneration_dx12.dll', 'libxess.dll', 'libxess_fg.dll', 'libxell.dll', 'omm-lib.dll',
          'D3D12\D3D12Core.dll', 'D3D12\d3d12SDKLayers.dll'
$missing = @($needed | Where-Object { -not (Test-Path -LiteralPath (Join-Path $folder $_)) })
# Windows' own layer, for the helper's other devices: the optional feature Graphics Tools.
if (-not (Test-Path -LiteralPath "$env:SystemRoot\System32\d3d12SDKLayers.dll")) { $missing += "Windows' feature Graphics Tools" }
if ($missing.Count -ne 0) { throw "Whole set not run, $folder has no $($missing -join ', ')" }
foreach ($name in 'whole_set', 'whole_set_planted') { Copy-Item -LiteralPath (Join-Path $OutDir "$name.exe") -Destination $folder -Force }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
# What the ticket asks for, in GB: the set, the rays with NRD or Ray Reconstruction, one upscaler and one frame generation at 4K. An estimate until the first
# run: the rows' MEMORY lines measure it, and one that takes more is red.
$video = 14
$ram = 12
$failed = @()
$ticket = Enter-CardTicket 'tw_helper_lifetime whole set' $video $ram -NoLock:$NoLock
try {
  $output = @(Invoke-OnCard (Join-Path $folder 'whole_set.exe') -Minutes 25 -NoLock)
  if ($LASTEXITCODE -ne 0) { $failed += 'the rows' }
  $output
  $most = @(0, 0)
  foreach ($line in $output) {
    if ($line -notmatch '^MEMORY .* at most (\d+) MB, private (\d+) MB, this program''s private (\d+) MB') { continue }
    $most = @([math]::Max($most[0], [int]$Matches[1] / 1024), [math]::Max($most[1], ([int]$Matches[2] + [int]$Matches[3]) / 1024))
  }
  'The ticket: {0} GB of video memory, {1} GB of RAM; measured {2:n1} and {3:n1}' -f $video, $ram, $most[0], $most[1]
  if ($most[0] -gt $video -or $most[1] -gt $ram) { $failed += "the ticket's numbers" }
  $output = @(Invoke-OnCard (Join-Path $folder 'whole_set_planted.exe') -Arguments first -Minutes 9 -NoLock)
  $output | ForEach-Object { "  planted: $_" }
  if ($LASTEXITCODE -eq 0 -or -not ($output -match '^FAIL .*: the debug layer is silent') -or -not ($output -match 'CreateShaderResourceView')) {
    $failed += 'the planted fault (not caught by the debug layer''s line)'
  } else {
    'Planted specular F0 in another format than its view: caught'
  }
} finally {
  if ($ticket) { Exit-GpuLock -Record $ticket }
}
if ($failed.Count -ne 0) { throw "Whole set: failed: $($failed -join ', ')" }
'Whole set: PASS'
$global:LASTEXITCODE = 0  # the planted one had to end with an error
