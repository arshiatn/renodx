# Rows of the add-ons' shader tables against the games' own shader bytes on the card (tests.cpp): Troy's and Pharaoh's water planes, Tales of
# Arise's cut-out materials. water_effects.hpp's patches are copied out of this tree into the build folder's water_patch.h (the add-on's
# header needs ReShade's). -Dumps: the Total War pack dumps, -Tales: the folder of Tales' csos, both only read.
# -Step build: the exe alone (the build queue's part); -Step run: the exe it made, under a shared ticket of tools/tw's GPU lock.
param([string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
      [string]$Tales = "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\nontw\shader_packs\tales\carve",
      [string]$OutDir = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [ValidateSet('', 'waters', 'masks')][string]$Part = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($OutDir) { Join-Path $OutDir 'tw_shader_rows' } else { Join-Path $repairRoot 'build\tw_shader_rows_test_amd64' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $twattila = Join-Path $repairRoot 'src\games\twattila'
  $water = [IO.File]::ReadAllText((Join-Path $twattila 'water_effects.hpp'))
  $typesStart = $water.IndexOf('struct WaterOpacity {')
  $typesEnd = $water.IndexOf("// The game's water shaders, read per game", $typesStart)
  $patchStart = $water.IndexOf('inline void DeclareCaustics(')
  $lastPatch = $water.IndexOf('inline std::vector<uint8_t> PatchWaterAbsorption(', $patchStart)
  $patchEnd = $water.IndexOf("`n}", $lastPatch)
  if ($typesStart -lt 0 -or $typesEnd -lt 0 -or $patchStart -lt 0 -or $lastPatch -lt 0 -or $patchEnd -lt 0) { throw 'water_effects.hpp changed: update run.ps1' }
  $constants = ($water -split "`r?`n" | Where-Object { $_ -match '^constexpr (UINT|float) WATER_' }) -join "`n"
  $dxbc = (Join-Path $twattila 'dxbc.hpp') -replace '\\', '/'
  $header = "#pragma once`n#include <windows.h>`n#include <algorithm>`n#include <array>`n#include <bit>`n#include <cmath>`n#include <cstdint>`n#include <optional>`n#include <ranges>`n#include <span>`n#include <string>`n#include <string_view>`n#include <vector>`n#include `"$dxbc`"`n" +
            "namespace water_patch {`nusing namespace twattila;`n$constants`n$($water.Substring($typesStart, $typesEnd - $typesStart))`n" +
            "$($water.Substring($patchStart, $patchEnd + 2 - $patchStart))`n}  // namespace water_patch`n"
  [IO.File]::WriteAllText((Join-Path $testBuild 'water_patch.h'), $header)
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "/I$testBuild" "$PSScriptRoot\tests.cpp" /Fe:shader_rows.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'shader rows test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shader_rows (GPU)' -Kind shared -NeedVramGb 2 -NeedRamGb 2 -SettleS 0
try {
  & (Join-Path $testBuild 'shader_rows.exe') $repairRoot $Dumps $Tales $(if ($Part) { $Part }) | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'shader rows test failed' }
} finally {
  Exit-GpuLock -Record $record
}
