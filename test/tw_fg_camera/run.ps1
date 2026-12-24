# Frame generation's camera (tests.cpp, R-2381 F, gate E10): MotionBetweenClips on what the add-on's SetCamera wrote, against
# doubles, with three controls that must miss; and that SetConstants (private, needs a Streamline session) takes both matrices
# from it. CPU only (no GPU, no lock). -Out: the build folder.
param([string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fg_camera') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
$setConstants = [regex]::Match((Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\dlaa_helper\fg_d3d12.hpp')), '(?s)void SetConstants\(.*?\n  \}\r?\n').Value
foreach ($line in 'MotionBetweenClips(shared.fg_view_projection, shared.fg_previous_view_projection,', 'std::span<const float, 3>(shared.fg_camera, 3)',
                  'constants.clipToPrevClip = to_matrix(clip_motion.to_previous.data());', 'constants.prevClipToClip = to_matrix(clip_motion.from_previous.data());',
                  'sl::float3(camera[0] + shared.fg_world[0], camera[1] + shared.fg_world[1], camera[2] + shared.fg_world[2])') {
  if (-not $setConstants.Contains($line)) { throw "FAIL: SetConstants does not say: $line" }
}
'PASS: SetConstants takes both matrices from MotionBetweenClips'
$includes = 'external\reshade', 'external\frozen\include', 'external\Detours\include', 'external\gtl\include' | ForEach-Object { '/I', (Join-Path $repairRoot $_) }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot @includes "$PSScriptRoot\tests.cpp" /Fo:fg_camera.obj /Fe:fg_camera.exe /link user32.lib d3d11.lib dxgi.lib advapi32.lib
if ($LASTEXITCODE -ne 0) { throw 'FG camera test compile failed' }
& (Join-Path $Out 'fg_camera.exe')
if ($LASTEXITCODE -ne 0) { throw 'FG camera test failed' }
