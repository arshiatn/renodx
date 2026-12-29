# The helper's shaders by name (dlaa_helper\build.ps1's kernels.obj, R-2592): every array of dxc's own headers against what
# main.cpp gets under the same name. Usage: run.ps1 <the helper's build folder>. Exit 1 on any difference.
param([Parameter(Mandatory)][string]$Helper)
$Helper = (Resolve-Path $Helper).Path
$names = @(Get-ChildItem "$Helper\kernels\*.h" | Where-Object Name -notmatch '^rt_\w+_twins\.h$' | ForEach-Object Name)  # those name pairs, no shader
$tests = foreach ($name in $names) {
  $array = [regex]::Match([IO.File]::ReadAllText("$Helper\kernels\$name"), '(\w+)(\[\d+\])?;').Groups[1].Value
  "  same &= Same(`"$name`", `"$array`", std::span<const unsigned char>($array));"
}
# dxc's headers are read, not included: with their listings they are past the 2 GB of source that clang takes.
$source = @('#include <algorithm>', '#include <cstdio>', '#include <cstdlib>', '#include <fstream>', '#include <iterator>', '#include <span>', '#include <string>', '#include <vector>') + ($names | ForEach-Object { "#include `"kernels/$_`"" }) + @(
  'static bool Same(const char* header, const std::string& name, std::span<const unsigned char> got) {'
  '  std::ifstream file(header, std::ios::binary);'
  '  const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());'
  '  std::vector<unsigned char> want;'
  '  if (const size_t array = text.find("unsigned char " + name + "[] = {"); array != std::string::npos) {'
  '    for (const char* at = text.c_str() + text.find(''{'', array) + 1;;) {'
  '      char* end = nullptr;'
  '      const unsigned long value = std::strtoul(at, &end, 0);'
  '      if (end == at) break;'
  '      want.push_back(static_cast<unsigned char>(value));'
  '      at = end + (*end == '','' ? 1 : 0);'
  '    }'
  '  }'
  '  const bool same = !want.empty() && std::ranges::equal(want, got);'
  '  if (!same) std::printf("FAIL %s: %zu bytes, dxc wrote %zu\n", name.c_str(), got.size(), want.size());'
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
