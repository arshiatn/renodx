# The Agility SDK in a folder with any letters (tests.cpp): the path texts of the helper and of Tales of Arise from the sources,
# compiled into the test. No game, no device, no graphics card. -Plant: the text before the cure in its place (helper: the ANSI
# path; tales: the UTF-8 bytes read as ANSI): the test must fail. -OutDir: default testbin\tw_agility_path\<worktree>.
param([ValidateSet('', 'helper', 'tales')][string]$Plant = '', [string]$OutDir = '',
      [string]$Core = 'D:\Dev\renodx\build\downloads\agility\1.621.0\extracted\build\native\bin\x64\D3D12Core.dll')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_agility_path') (Split-Path -Leaf $root) }
if ($Plant -ne '') { $OutDir = "$($OutDir)_$Plant" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$taken = {
  param([string]$File, [string]$Pattern)
  $found = [regex]::Matches([IO.File]::ReadAllText((Join-Path $root $File)), $Pattern)
  if ($found.Count -ne 1) { throw "$File holds the text $($found.Count) times, not once" }
  ($found[0].Groups[1].Value -replace '\s*\r?\n\s*', ' ')
}
$helper = & $taken 'src\games\twattila\dlaa_helper\rt_d3d12.hpp' 'CreateDeviceFactory\(AGILITY_SDK_VERSION, (.+),\s*IID_PPV_ARGS'
$writer = & $taken 'src\games\talesofarise\dlss_graphics.hpp' '(?s)(const std::u8string agility_path = .+?agility_folder\.assign\(.+?\);)'
$file = & $taken 'src\games\talesofarise_dlss\rt_shadows.hpp' 'agility_folder\.empty\(\) && std::filesystem::exists\((.+)\)\) \{'
if ($Plant -eq 'helper') { $helper = '(agility.string() + "\\").c_str()' }
if ($Plant -eq 'tales') { $file = 'std::filesystem::path(agility_folder) / "D3D12Core.dll"' }
[IO.File]::WriteAllText((Join-Path $OutDir 'product_path.h'), "#define HELPER_PATH $helper`n#define TALES_WRITER $writer`n#define TALES_FILE $file`n")
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Push-Location $OutDir
try {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $OutDir "$PSScriptRoot\tests.cpp" /Fe:agility_path.exe /link d3d12.lib
  if ($LASTEXITCODE -ne 0) { throw 'Agility path test compile failed' }
  & (Join-Path $OutDir 'agility_path.exe') $Core
  if ($LASTEXITCODE -ne 0) { throw 'Agility path test failed' }
} finally { Pop-Location }
