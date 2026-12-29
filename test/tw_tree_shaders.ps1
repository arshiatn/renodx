# Dot-sourced by the run.ps1 of a test that judges the add-on's own D3D11 shaders.

# The shader compiler of the build whose include folder is $Include.
function Get-BuildFxc([string]$Include) {
  (Select-String -LiteralPath (Join-Path (Split-Path $Include) 'CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
}

# $Names (file names without .hlsl) compiled from the tree as CMake's rule does, ahead of the build's in $OutDir\embed\shaders.h: a build
# folder older than the tree does not hand the test an older shader.
function Write-TreeShaders([string]$Twattila, [string]$Include, [string]$OutDir, [string]$Fxc, [string[]]$Names) {
  New-Item -ItemType Directory -Force -Path (Join-Path $OutDir 'embed') | Out-Null
  $embedded = "#pragma once`n#include <cstdint>`n#include <span>`n"
  foreach ($file in $Names) {
    $name, $target = $file.Split('.')
    $code = Join-Path $OutDir "$name.cso"
    & $Fxc (Join-Path $Twattila "$file.hlsl") /T $target /D "__SHADER_TARGET_MAJOR=$($target.Split('_')[1])" /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect /E main /Fo $code | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$file`: fxc failed" }
    $embedded += "#define __${name}_EMBED_FILE`ninline constexpr std::uint8_t __${name}_base[] = {$([IO.File]::ReadAllBytes($code) -join ', ')};`n" +
                 "inline constexpr std::span<const std::uint8_t> __${name}{__${name}_base};`n"
  }
  $embedded += "#include `"$(($Include -replace '\\', '/'))/embed/shaders.h`"`n"
  [IO.File]::WriteAllText((Join-Path $OutDir 'embed\shaders.h'), $embedded)
}
