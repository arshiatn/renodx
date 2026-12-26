# A CPU without SSE4.1 (main.cpp, the store-forward multiplies' three forms): with main.cpp's question taken out game_code_test must be red at
# its line for that CPU, and green with main.cpp as it is. Behind build.ps1 -Test. -TestOut: that run's folder (game_code_test.exe), -Dll: its
# DLL, -Elf: the game's Linux executable, -Out: a folder for this run. A sixteenth of the long runs each: every other check runs in each part.
param([Parameter(Mandatory)][string]$TestOut, [Parameter(Mandatory)][string]$Dll, [Parameter(Mandatory)][string]$Elf, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
$plugin = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
Copy-Item -LiteralPath (Join-Path $TestOut 'game_code_test.exe') -Destination $Out -Force
$text = [IO.File]::ReadAllText("$plugin\main.cpp")
$question = '} else if (isa.sse41 != cpu_isa::ISA_USABLE) {'
if ($text.Split([string[]]@($question), [StringSplitOptions]::None).Count -ne 2) { throw "main.cpp must say once: $question" }
[IO.File]::WriteAllText("$Out\main.cpp", $text.Replace($question, '} else if (false) {'))
Set-Location -LiteralPath $Out
# Its includes are found beside the real main.cpp.
& 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo -std:c++20 /O2 /MT /EHsc /DWIN32 /D_WINDOWS -DNOMINMAX /LD /I $plugin "$Out\main.cpp" "/Fo$Out\planted.obj" "/Fe$Out\planted.dll" /link kernel32.lib
if ($LASTEXITCODE -ne 0) { throw 'the planted DLL does not compile' }
$line = 'FAIL: multiply: without SSE4.1, or StlfSse41Arm 0, the three SSE4.1 forms get no slot'
$bad = @()
foreach ($run in @(@('as it is', $Dll, $false), @('without the question', "$Out\planted.dll", $true))) {
  $name, $module, $red = $run
  $said = @(& "$Out\game_code_test.exe" $module $Elf -part 1/16)
  $code = $LASTEXITCODE
  $said | Where-Object { $_ -like 'FAIL*' -or $_ -like 'SKIPPED*' } | Select-Object -First 8
  $seen = @($said | Where-Object { $_.StartsWith($line) }).Count -ne 0
  "${name}: exit $code, its line $(if ($seen) { 'red' } else { 'not red' })"
  if ($code -eq 77 -or $seen -ne $red -or (-not $red -and $code -ne 0)) { $bad += $(if ($red) { 'NOT CAUGHT: a CPU without SSE4.1 gets the SSE4.1 kernels' } else { 'main.cpp as it is' }) }
}
if ($bad.Count -ne 0) { throw ($bad -join ', ') }
'PASS'
exit 0  # the planted DLL's run ended with an error, as it must
