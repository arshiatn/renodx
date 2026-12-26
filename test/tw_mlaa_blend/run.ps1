# The last pass of the games' own MLAA (src/games/twattila/mlaa_blend_ps.hlsli; each game's shaders/mlaa00_*) on the GPU
# against the game's own bytes (tests.cpp: bars and rows). -GameShaders: the folder holding the games' shader dumps
# (dump_shader_<game>_pack\cso\0x<hash>.<target>.cso), only read. Ours are compiled here with the build's fxc flags; the
# counter and the planted faults are copies of the shared text with one change each, in the build folder.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock).
# -NoLock: the caller already holds the GPU lock.
# RENODX_TW_TEST_STEP=build: compiled, not run; then -SkipBuild: run, not compiled (no build slot held while waiting for the card).
param([string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [string]$BuildDir = '', [string]$Lock = '', [switch]$NoLock, [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($BuildDir -eq '') { $BuildDir = Join-Path $repairRoot 'build\tw_mlaa_blend_test' }
$games = Join-Path $repairRoot 'src\games'
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $BuildDir
$caseList = Join-Path $BuildDir 'cases.txt'
if ($SkipBuild) {
  $cases = @(Get-Content -LiteralPath $caseList)
} else {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$PSScriptRoot\tests.cpp" /Fe:mlaa_blend.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'MLAA blend test compile failed' }

  $fxc = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe'
  function Compile([string]$Source, [string]$Out, [string]$Target) {
    $flags = @('/D', "__SHADER_TARGET_MAJOR=$($Target[3])", '/D', "__SHADER_TARGET_MINOR=$($Target[5])", '/DNDEBUG', '/Gec')
    # Its warnings go to stderr: not errors here (the exit code is).
    $ErrorActionPreference = 'Continue'
    & $fxc $Source -T $Target @flags /nologo /O3 /Qstrip_reflect -E main -Fo $Out 2>$null | Out-Null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $Source" }
  }

  $body = [IO.File]::ReadAllText((Join-Path $games 'twattila\mlaa_blend_ps.hlsli')).Replace("`r`n", "`n")
  $math = (Join-Path $repairRoot 'src\shaders\math.hlsl') -replace '\\', '/'
  $body = $body.Replace('"../../shaders/math.hlsl"', "`"$math`"")
  # $Text with $Old, which stands there $Count times, replaced (at place $Only alone when it is not negative).
  function Swap([string]$Text, [string]$Old, [string]$New, [int]$Count = 1, [int]$Only = -1) {
    $parts = $Text -split [regex]::Escape($Old)
    if ($parts.Count -ne $Count + 1) { throw "mlaa_blend_ps.hlsli changed ('$Old'): update run.ps1" }
    $result = $parts[0]
    for ($i = 1; $i -lt $parts.Count; ++$i) { $result += $(if ($Only -lt 0 -or $Only -eq $i - 1) { $New } else { $Old }) + $parts[$i] }
    $result
  }
  $root = 'blended = renodx::math::SignSqrt(share * (neighbor * abs(neighbor) - squared) + squared);'
  $variants = [ordered]@{ 'counter' = Swap $body $root ($root + ' blended += 100.f;') }
  $sides = 'above', 'below', 'right', 'left'
  for ($side = 0; $side -lt 4; ++$side) {
    # The function twice, the second with the game's limit: one of the four calls takes that one.
    $start = $body.IndexOf('float4 MlaaBlendEdge(')
    $end = $body.IndexOf('float4 MlaaBlend(float4 position)')
    if ($start -lt 0 -or $end -lt $start) { throw 'mlaa_blend_ps.hlsli changed: update run.ps1' }
    $limited = Swap $body.Substring($start, $end - $start) $root ($root + ' blended = min(blended, 1.f);')
    $limited = Swap $limited 'float4 MlaaBlendEdge(' 'float4 MlaaBlendEdgeLimited('
    $variants["the limit left in, the edge $($sides[$side])"] = $body.Substring(0, $end) + $limited + (Swap $body.Substring($end) 'MlaaBlendEdge(' 'MlaaBlendEdgeLimited(' 4 $side)
  }
  $variants['the squares without their sign'] = Swap (Swap $body 'color * abs(color)' 'color * color') 'neighbor * abs(neighbor)' 'neighbor * neighbor'
  $variants['t1 and t2 swapped'] = Swap (Swap $body 'register(t1)' 'register(t9)') 'register(t2)' 'register(t1)' | ForEach-Object { Swap $_ 'register(t9)' 'register(t2)' }

  $cases = @()
  $shaders = [ordered]@{ 'twattila' = '0xE311B98C.ps_4_0'; 'twthronesofbritannia' = '0xE311B98C.ps_4_0'; 'twrome2' = '0x022EAC59.ps_4_0'; 'twshogun2completeedition' = '0x950E67AE.ps_5_0' }
  foreach ($game in $shaders.Keys) {
    $hash, $target = $shaders[$game] -split '\.'
    $source = Join-Path $games "$game\shaders\mlaa00_$hash.$target.hlsl"
    $gameCso = Join-Path $GameShaders "dump_shader_$($game -replace '^twshogun2completeedition$', 'shogun2')`_pack\cso\$hash.$target.cso"
    if (-not (Test-Path -LiteralPath $gameCso)) { throw "no game shader $gameCso" }
    $ours = Join-Path $BuildDir "$game.cso"
    Compile $source $ours $target
    $text = [IO.File]::ReadAllText($source)
    $names = @('counter')
    if ($game -eq 'twattila') { $names = @($variants.Keys) }  # one shared text: its faults once
    for ($i = 0; $i -lt $names.Count; ++$i) {
      $copy = Join-Path $BuildDir "$game.$i"
      [IO.File]::WriteAllText("$copy.hlsli", $variants[$names[$i]])
      [IO.File]::WriteAllText("$copy.hlsl", [regex]::Replace($text, '#include "[^"]*mlaa_blend_ps\.hlsli"', "#include `"$game.$i.hlsli`""))
      if ([IO.File]::ReadAllText("$copy.hlsl") -eq $text) { throw "$source changed: update run.ps1" }
      Compile "$copy.hlsl" "$copy.cso" $target
      if ($i -eq 0) { $cases += @('game', "$game $hash", $gameCso, $ours, "$copy.cso") } else { $cases += @('fault', $names[$i], $gameCso, "$copy.cso") }
    }
  }
  Set-Content -LiteralPath $caseList -Value $cases -Encoding utf8
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { "built, not run (RENODX_TW_TEST_STEP=build): $($cases.Count) words of rows"; exit 0 }
# Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_mlaa_blend (GPU)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $BuildDir 'mlaa_blend.exe') @cases | Tee-Object -FilePath (Join-Path $BuildDir 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'MLAA blend test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
exit 0
