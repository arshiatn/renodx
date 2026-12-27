# Dot-sourced by the tests' run.ps1: what the programs of many planted faults read alike, compiled once (clang-cl's /Yc and /Yu).

# Everything `$Header` (from the tree's root) includes before its first line of code, and `$First` before that, as a precompiled part `$Out`.pch: a fault
# changes `$Header` alone, so every program with one stands on the same part. `$Flags`: the programs' own words (defines, folders, /O), all of them.
# `$Skip`: an include that has to stay out. Gives back the words that a program over it adds. Not `$Out`.obj:
# clang writes the part's code into each program too, and with both the linker finds every plain function twice.
function New-PrecompiledPart {
  param([Parameter(Mandatory)][string]$Root, [Parameter(Mandatory)][string]$Header, [Parameter(Mandatory)][string]$Out, [Parameter(Mandatory)][string[]]$Flags, [string[]]$First = @(), [string]$Skip = '')
  $ErrorActionPreference = 'Continue'  # a warning on clang's second stream is no error
  $folder = Split-Path $Header
  $lines = @($First)
  foreach ($line in [IO.File]::ReadAllLines((Join-Path $Root $Header))) {
    if ($line -match '^\s*(//.*)?$' -or $line -match '^#pragma once') { continue }
    if ($line -notmatch '^#') { break }
    if ($Skip -and $line.Contains($Skip)) { continue }
    if ($line -match '^#include "(\.[^"]*)"') { $line = "#include `"$([IO.Path]::GetFullPath((Join-Path $Root (Join-Path $folder $Matches[1]))).Replace('\', '/'))`"" }
    $lines += $line
  }
  $name = Split-Path -Leaf $Out
  [IO.File]::WriteAllLines("$Out.hpp", [string[]]$lines)
  [IO.File]::WriteAllText("$Out.cpp", '')
  $over = @("/FI$Out.hpp", "/Fp$Out.pch")
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @Flags @over "/Yc$Out.hpp" /c "$Out.cpp" "/Fo$Out.obj" | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "the part $name does not compile" }
  $over + "/Yu$Out.hpp"
}
