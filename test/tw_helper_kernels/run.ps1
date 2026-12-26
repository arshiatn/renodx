# The helper's shaders by name (dlaa_helper\build.ps1's kernels.obj, R-2592): every array of dxc's own headers against what
# main.cpp gets under the same name. Usage: run.ps1 <the helper's build folder>. Exit 1 on any difference.
param([Parameter(Mandatory)][string]$Helper)
$Helper = (Resolve-Path $Helper).Path
$names = @(Get-ChildItem "$Helper\kernels\*.h" | Where-Object Name -notmatch '^rt_\w+_twins\.h$' | ForEach-Object Name)  # those name pairs, no shader
$tests = foreach ($name in $names) {
  $array = [regex]::Match([IO.File]::ReadAllText("$Helper\kernels\$name"), '(\w+)(\[\d+\])?;').Groups[1].Value
  "  same &= Same(`"$array`", std::span<const unsigned char>(dxc::$array), std::span<const unsigned char>($array));"
}
$source = @('#include <algorithm>', '#include <cstdio>', '#include <span>') + ($names | ForEach-Object { "#include `"kernels/$_`"" }) + 'namespace dxc {' + ($names | ForEach-Object { "#include `"$_`"" }) + @(
  '}  // namespace dxc'
  'static bool Same(const char* name, std::span<const unsigned char> want, std::span<const unsigned char> got) {'
  '  const bool same = std::ranges::equal(want, got);'
  '  if (!same) std::printf("FAIL %s: %zu bytes, dxc wrote %zu\n", name, got.size(), want.size());'
  '  return same;'
  '}'
  'int main() {'
  '  bool same = true;') + $tests + "  std::printf(`"%s: $($names.Count) shaders\n`", same ? `"PASS`" : `"FAIL`");" + '  return same ? 0 : 1;' + '}'
[IO.File]::WriteAllLines("$Helper\kernels_test.cpp", $source)
Push-Location $Helper
try {
  & "C:\Program Files\LLVM\bin\clang-cl.exe" /nologo -std:c++20 /Od /MT /EHsc -D_ITERATOR_DEBUG_LEVEL=0 "/I$Helper" kernels_test.cpp kernels.obj /Fe:kernels_test.exe
  if ($LASTEXITCODE -ne 0) { throw "kernels_test.cpp failed to build (clang-cl exit $LASTEXITCODE)" }
  & .\kernels_test.exe
  exit $LASTEXITCODE
} finally { Pop-Location }
