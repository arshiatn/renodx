# Dot-sourced by the tests' run.ps1: what the programs of many planted faults read alike, compiled once (clang-cl's /Yc and /Yu).

# `$Lines` (a source's first lines: #define, #include) as a precompiled part `$Out`.pch. `$Flags`: the programs' own words (defines, folders, /O), all of
# them. Gives back the words that a program over it adds. No header that a fault changes may come in with `$Lines`: clang refuses such a program
# ("has been modified since the precompiled header was built"). Not `$Out`.obj: clang writes the part's code into each program too, and with both the
# linker finds every plain function twice.
function New-PrecompiledPart([Parameter(Mandatory)][string[]]$Lines, [Parameter(Mandatory)][string]$Out, [Parameter(Mandatory)][string[]]$Flags) {
  $ErrorActionPreference = 'Continue'  # a warning on clang's second stream is no error
  [IO.File]::WriteAllLines("$Out.hpp", $Lines)
  [IO.File]::WriteAllText("$Out.cpp", '')
  $over = @("/FI$Out.hpp", "/Fp$Out.pch")
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @Flags @over "/Yc$Out.hpp" /c "$Out.cpp" "/Fo$Out.obj" | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "the part $(Split-Path -Leaf $Out) does not compile" }
  $over + "/Yu$Out.hpp"
}
