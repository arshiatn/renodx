# Dot-sourced by the tests' run.ps1: copies of this tree's sources with one text changed (planted faults, an older formula).

# `$Source` with its one `$Old` made `$New`, as `$Out`: stops where `$Old` is not there exactly once.
function Write-ChangedText([string]$Source, [string]$Out, [string]$Old, [string]$New) {
  $text = [IO.File]::ReadAllText($Source).Replace("`r`n", "`n")
  $Old = $Old.Replace("`r`n", "`n")
  if (($text.Length - $text.Replace($Old, '').Length) -ne $Old.Length) { throw "not there once in $Source`: $Old" }
  [IO.File]::WriteAllText($Out, $text.Replace($Old, $New.Replace("`r`n", "`n")))
}

# Torch and Fire Shadows' pick (sss_lights.cs_5_0.hlsl of `$Twattila`) with the score it had before NVIDIA's, as `$Out`: what the
# tests hold against older commits' picks. Compiled with /I `$Twattila and its two forms' defines.
function Write-LightsWithOldScore([string]$Twattila, [string]$Out) {
  Write-ChangedText (Join-Path $Twattila 'sss_lights.cs_5_0.hlsl') $Out @'
dot(colour, float3(0.2126f, 0.7152f, 0.0722f)) * light.w * light.w * lerp(BEHIND_CAMERA_PENALTY, 1.f, in_front)
                              / max(dot(offset, offset), 0.01f * g_sss_units_per_metre * g_sss_units_per_metre);
'@ 'max(colour.r, max(colour.g, colour.b)) * light.w * light.w / max(dot(offset, offset), 1.f);'
}
