# built_shaders.ps1 on a small game of its own in two small trees: what it must let through and what it must refuse, each by the
# line it has to say. No compiler, no card, 2 s. -OutDir: where the trees go (default the maintainer's excluded test folder).
param([string]$OutDir = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_built_shaders\$(Split-Path -Leaf (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))" }
$others = $env:RENODX_TW_OTHER_SHADERS
$env:RENODX_TW_OTHER_SHADERS = $null
$tree = Join-Path $OutDir 'tree'
$twin = Join-Path $OutDir 'twin'
$include = "$tree\build\small.include"
$then = [datetime]::UtcNow.AddHours(-2)
function Set-Text([string]$Path, [string]$Text, [int]$Minutes) {
  New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Path) | Out-Null
  [IO.File]::WriteAllText($Path, $Text)
  [IO.File]::SetLastWriteTimeUtc($Path, $then.AddMinutes($Minutes))
}
$cases = @(
  @{ Name = 'fresh'; Change = {} },
  @{ Name = 'a file of it'; Change = {}; Include = "$include\embed\0x0000000A.cso" },
  @{ Name = 'another tree, the same text'; Change = {}; Root = $twin },
  @{ Name = 'another tree, other line ends'; Root = $twin; Change = { Set-Text "$twin\src\shaders\deep.hlsli" "float deep;`r`n" 0 } },
  @{ Name = 'through a link'; Change = { New-Item -ItemType Junction -Path "$twin\build\small.include" -Target $include | Out-Null }; Root = $twin; Include = "$twin\build\small.include" },
  @{ Name = 'a skipped folder'; Change = { Set-Text "$tree\src\games\small\.old\0x0000000F.ps_5_0.hlsl" 'x' 30 } },
  @{ Name = 'made by hand'; Change = {}; Include = "$OutDir\by_hand"; Says = 'NOT CHECKED' },
  @{ Name = 'on purpose'; Change = { $env:RENODX_TW_OTHER_SHADERS = '1'; Set-Text "$tree\src\games\small\plain.cs_5_0.hlsl" 'new' 30 }; Says = 'NOT CHECKED' },
  @{ Name = 'an edited shader'; Change = { Set-Text "$tree\src\games\small\plain.cs_5_0.hlsl" 'new' 30 }; Fails = 'plain.cs_5_0.hlsl: built before its source' },
  @{ Name = 'an edited include of an include'; Change = { Set-Text "$tree\src\shaders\deep.hlsli" 'new' 30 }; Fails = '0x0000000A.ps_5_0.hlsl: built before its source' },
  @{ Name = 'an old header beside a new .cso'; Change = { [IO.File]::SetLastWriteTimeUtc("$include\embed\plain.cso", $then.AddMinutes(30)) }; Fails = 'plain.cs_5_0.hlsl: built before its source' },
  @{ Name = 'a half-empty folder'; Change = { Remove-Item -LiteralPath "$include\embed\plain.h" }; Fails = 'plain.cs_5_0.hlsl: not built' },
  @{ Name = 'one of two forms missing'; Change = { Remove-Item -LiteralPath "$include\embed\both_dx12.cso" }; Fails = 'both.ps_5_x.hlsl: not built' },
  @{ Name = 'another tree, another include'; Root = $twin; Change = { Set-Text "$twin\src\shaders\deep.hlsli" 'float other;' 0 }; Fails = 'built from another deep.hlsli' },
  @{ Name = 'a new shader in this tree'; Root = $twin; Change = { Set-Text "$twin\src\games\small\added.ps_5_0.hlsl" 'x' 0 }; Fails = 'added.ps_5_0.hlsl: not in' },
  @{ Name = 'no folder'; Change = {}; Include = "$tree\build\none.include"; Fails = 'build the add-on first' }
)
$bad = 0
try {
  foreach ($case in $cases) {
    foreach ($old in $twin, $tree, "$OutDir\by_hand") {
      # The link alone first: never what it points to.
      if (Test-Path -LiteralPath "$old\build\small.include") { if ((Get-Item -LiteralPath "$old\build\small.include" -Force).LinkType) { [IO.Directory]::Delete("$old\build\small.include") } }
      if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force -Confirm:$false }
    }
    $env:RENODX_TW_OTHER_SHADERS = $null
    foreach ($root in $tree, $twin) {
      Set-Text "$root\src\games\small\first_0x0000000A.ps_5_0.hlsl" "#include `"./near.hlsli`"`n" 0
      Set-Text "$root\src\games\small\near.hlsli" "  # include `"../../shaders/deep.hlsli`"`n#include `"./host.hpp`"`n" 0
      Set-Text "$root\src\games\small\host.hpp" 'not a shader file' 60
      Set-Text "$root\src\shaders\deep.hlsli" "float deep;`n" 0
      Set-Text "$root\src\games\small\plain.cs_5_0.hlsl" 'float plain;' 0
      Set-Text "$root\src\games\small\both.ps_5_x.hlsl" 'float both;' 0
      New-Item -ItemType Directory -Force -Path "$root\build" | Out-Null
    }
    Set-Text "$tree\build\CMakeCache.txt" "A=1`r`nCMAKE_HOME_DIRECTORY:INTERNAL=$($tree.Replace('\', '/'))`r`nB=2`r`n" 0
    foreach ($name in '0x0000000A', 'plain', 'both_dx11', 'both_dx12') { foreach ($end in 'cso', 'h') { Set-Text "$include\embed\$name.$end" $name 10 } }
    Set-Text "$OutDir\by_hand\embed\plain.cso" 'x' 10
    & $case.Change
    $said = try { "$(Assert-BuiltShaders $(if ($case.Root) { $case.Root } else { $tree }) $(if ($case.Include) { $case.Include } else { $include }) 6>&1)" } catch { "THROWS $_" }
    $is_right = if ($case.Fails) { $said.StartsWith('THROWS ') -and $said.Contains($case.Fails) } elseif ($case.Says) { $said.StartsWith($case.Says) } else { $said -eq '' }
    if (-not $is_right) { ++$bad }
    "$(if ($is_right) { 'PASS' } else { 'FAIL' }) $($case.Name)$(if ($said) { ": $(($said -split "`n" | Select-Object -First 2) -join ' ')" })"
  }
} finally {
  $env:RENODX_TW_OTHER_SHADERS = $others
}
if ($bad) { throw "built_shaders.ps1: $bad of $($cases.Count) cases are wrong" }
"PASS $($cases.Count) cases"
