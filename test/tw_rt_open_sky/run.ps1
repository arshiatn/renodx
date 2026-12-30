# The helper's rays on open surfaces and the sky (tests.cpp): specular occlusion and the reflections' share on an open or
# roofed ground, Path-Traced Ambient's sky on open surfaces, the fog's sky texels; the helper's own rt_path.cs_6_5.hlsl and
# rt_fog.cs_6_5.hlsl on the GPU. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Expect exact (default: the helper since its fixes) | now (the old helper's values hold, the exact ones fail: the bias seen).
# -Part: one part's number (tests.cpp's list), with those that share its block; 0 = every part.
# -NoLock: the caller already holds the GPU lock.
# -CompileOnly / -NoCompile: the program and its shaders (inside build_lock: tw_translate_ahead.ps1), then the run. -Out: the test program's folder.
param([string]$Bin = '', [ValidateSet('exact', 'now')][string]$Expect = 'exact', [int]$Part = 0, [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile, [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_open_sky'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree: two lanes may build this test at once.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_open_sky'
$testBuild = if ($Out -ne '') { $Out } else { Join-Path $testBuild (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  # shine_word.hpp (part 18): the helper's own word "ReSTIR PT brought the shine", cut out of rt_d3d12.hpp, and the planted fault in it.
  $helper = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_d3d12.hpp')).Replace("`r`n", "`n")
  $number = [regex]::Matches($helper, '(?m)^ *(static constexpr uint32_t LIGHTS_SHINE_IN_PATHS = [^;\n]+;)$')
  $word = [regex]::Matches($helper, '(?m)^ *\| (\([^\n]*\? LIGHTS_SHINE_IN_PATHS : 0u\))$')
  if ($number.Count -ne 1 -or $word.Count -ne 1) { throw "rt_d3d12.hpp: LIGHTS_SHINE_IN_PATHS found $($number.Count) times, its word $($word.Count) times (want 1 and 1)" }
  $sent = $word[0].Groups[1].Value
  $planted = $sent.Replace('(shine_in_paths ?', '((shine_in_paths && !water_kernel) ?')
  [IO.File]::WriteAllText((Join-Path $testBuild 'shine_word.hpp'), (@(
        '#pragma once', '#include <cstdint>', 'namespace shine_word {', $number[0].Groups[1].Value,
        "inline uint32_t Shipped(bool shine_in_paths, [[maybe_unused]] bool water_kernel) { return $sent; }",
        "inline uint32_t Planted(bool shine_in_paths, [[maybe_unused]] bool water_kernel) { return $planted; }", '}', '') -join "`n"))
  # shine_ask.hpp (part 35): the helper's own decision whether the Light Bounce's ray serves the shine, and its planted faults.
  $start = '        if (shine_limit != 0 && (path_traced || environment)) {'
  $from = $helper.IndexOf($start)
  if ($from -lt 0 -or $helper.IndexOf($start, $from + 1) -ge 0) { throw 'rt_d3d12.hpp: the decision about the shine is not there once' }
  $end = "`n        }`n"
  $ask = $helper.Substring($from, $helper.IndexOf($end, $from) + $end.Length - $from)
  $faults = @(
    @("last frame's words read", 'shine_kept_.frame == frame && ', ''),
    @('a half-size bounce taken as full', 'constants.bounce_scale == 1 && constants.bounce_width == width && constants.bounce_height == height && ', ''),
    @('a reach of 50 m taken', 'reach >= 1.0e4f', 'reach > 0.f'),
    @('a distance from the camera taken', ' && constants.bounce_camera_range == 0.f', ''),
    @('fewer paths than pixels taken', ' && !paths_in_lines', ''),
    @("the bounce's reach asked alone", 'std::min(constants.bounce_range, constants.sky_range) : constants.bounce_range', 'constants.bounce_range : constants.bounce_range'),
    @('haze in one request taken for both', 'shine_kept_.haze == haze && ', ''),
    @('the denoiser asked in place of the reuse', '!reuse && ', '')
  )
  $forms = @("  void Shipped() {`n$ask  }")
  $names = @('{nullptr, &Ask::Shipped}')
  foreach ($fault in $faults) {
    if ($ask.Split([string[]]@($fault[1]), 'None').Count -ne 2) { throw "rt_d3d12.hpp: not once in the decision about the shine: $($fault[1])" }
    $forms += "  void Planted$($names.Count)() {`n$($ask.Replace($fault[1], $fault[2]))  }"
    $names += "{`"$($fault[0])`", &Ask::Planted$($names.Count)}"
  }
  [IO.File]::WriteAllText((Join-Path $testBuild 'shine_ask.hpp'), (@('#pragma once', '#include <utility>', 'namespace shine_ask {', 'struct Ask : Words {') + $forms + @('};',
        "inline const std::array<std::pair<const char*, void (Ask::*)()>, $($names.Count)> FORMS = {{$($names -join ', ')}};", '}', '') -join "`n"))
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $testBuild "$testRoot\tests.cpp" /Fe:rt_open_sky.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Open sky test compile failed' }
}
$words = @($repairRoot, $Bin, $Expect) + $(if ($Part) { @([string]$Part) } else { @() })
if ($CompileOnly) {
  . (Join-Path $PSScriptRoot '..\tw_translate_ahead.ps1')
  Invoke-TranslateAhead -Folder $testBuild -Runs @{ Exe = (Join-Path $testBuild 'rt_open_sky.exe'); Arguments = $words; Note = $(if ($Part) { "part $Part" } else { 'every part' }) }
  return
}
. (Join-Path $PSScriptRoot '..\tw_ask_for_card.ps1')
# Its sums on the processor stand before the card is asked for. The driver's first translation of its 247 programs takes most of the time (30 minutes were
# one part too few on a full PC).
Invoke-AskingForCard (Join-Path $testBuild 'rt_open_sky.exe') $words -Note "tw_rt_open_sky $Expect" -Minutes 45 -NoLock:$NoLock | Tee-Object -FilePath (Join-Path $testBuild "last_run_$Expect$(if ($Part) { "_$Part" }).txt")
if ($LASTEXITCODE -ne 0) { throw 'Open sky test failed' }
