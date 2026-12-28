# The helper's rays on open surfaces and the sky (tests.cpp): specular occlusion and the reflections' share on an open or
# roofed ground, Path-Traced Ambient's sky on open surfaces, the fog's sky texels; the helper's own rt_path.cs_6_5.hlsl and
# rt_fog.cs_6_5.hlsl on the GPU. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Expect exact (default: the helper since its fixes) | now (the old helper's values hold, the exact ones fail: the bias seen).
# -Lock: a shared ticket of tools/tw's GPU lock from where the exe asks for the card, its sums on the processor behind it (another lock file;
# '' = the default gpu_job.lock ticket).
# -NoLock: the caller already holds the GPU lock.
# -CompileOnly / -NoCompile: the program and its shaders (inside build_lock: tw_translate_ahead.ps1), then the run. -Out: the test program's folder.
param([string]$Bin = '', [ValidateSet('exact', 'now')][string]$Expect = 'exact', [string]$Lock = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile, [string]$Out = '')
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
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $testBuild "$testRoot\tests.cpp" /Fe:rt_open_sky.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Open sky test compile failed' }
}
if ($CompileOnly) {
  . (Join-Path $PSScriptRoot '..\tw_translate_ahead.ps1')
  Invoke-TranslateAhead -Folder $testBuild -Runs @{ Exe = (Join-Path $testBuild 'rt_open_sky.exe'); Arguments = $repairRoot, $Bin, $Expect; Note = 'every part' }
  return
}
$start = New-Object Diagnostics.ProcessStartInfo (Join-Path $testBuild 'rt_open_sky.exe')
$start.Arguments = "`"$repairRoot`" `"$Bin`" $Expect ask"
$start.WorkingDirectory = $testBuild
$start.UseShellExecute = $false
$start.RedirectStandardInput = $true
$start.RedirectStandardOutput = $true
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$test = [Diagnostics.Process]::Start($start)
try {
  $before = @(while ($null -ne ($line = $test.StandardOutput.ReadLine()) -and $line -ne 'the card, please') { $line })
  if ($null -eq $line) {
    $before
    throw 'Open sky test failed before it asked for the card'
  }
  if ($NoLock) {
    'The GPU run under the caller''s lock (-NoLock).'
  } elseif (Test-Path -LiteralPath $lockModule) {
    Import-Module $lockModule -Force
    # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
    $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_rt_open_sky $Expect (GPU)" -Kind shared -SettleS 0 -NeedVramGb 5 -NeedRamGb 2 -Lock $Lock
  } else {
    "No $lockModule`: the GPU run without the lock."
  }
  $test.StandardInput.WriteLine('it is yours')
  & { $before; while ($null -ne ($line = $test.StandardOutput.ReadLine())) { $line } } | Tee-Object -FilePath (Join-Path $testBuild "last_run_$Expect.txt")
  $test.WaitForExit()
  if ($test.ExitCode -ne 0) { throw 'Open sky test failed' }
} finally {
  if (-not $test.HasExited) { $test.Kill() }
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
