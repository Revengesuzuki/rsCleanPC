# Does Windows refuse what rscleanpc calls damaged? Changes one place of a program, a DLL or a settings file at a time,
# starts the program and compares that with the exit code. It runs after the other steps of the job start in windows.yml.
# SPDX-License-Identifier: GPL-3.0-or-later
$PSNativeCommandUseErrorActionPreference = $false
Add-Type -Name Kernel -Namespace Win -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint mode);'
[Win.Kernel]::SetErrorMode(0x8003) | Out-Null  # without a window that waits for somebody
$bad = 0

# $starts and $result are what is expected.
function Compare-Case($name, $starts, $result, $program = "app.exe") {
  $code = "refused"
  try {
    $start = [Diagnostics.ProcessStartInfo]::new("$PWD/damaged/$name/$program")
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $start.RedirectStandardError = $true
    $process = [Diagnostics.Process]::Start($start)
    if ($process.WaitForExit(20000)) { $code = "0x{0:X8}" -f $process.ExitCode } else { $process.Kill(); $code = "hangs" }
  } catch { $code = "refused, " + $_.Exception.InnerException.NativeErrorCode }
  $text = & build/Release/rscleanpc.exe "damaged/$name"
  $wrong = ($code -eq "0x00000000") -ne $starts -or $LASTEXITCODE -ne $result
  if ($wrong) { $script:bad++ }
  "{0,-34} {1,-14} rscleanpc {2}{3}" -f $name, $code, $LASTEXITCODE, $(if ($wrong) { "  WRONG" })
  if ($wrong) { $text }
}

function New-Case($name, $from) {
  New-Item -ItemType Directory "damaged/$name" -Force | Out-Null
  Copy-Item "$from/*" "damaged/$name" -Recurse
}

$file = [IO.File]::ReadAllBytes("$PWD/start/cases/static/app.exe")
$pe = [BitConverter]::ToInt32($file, 0x3C)
$opt = $pe + 24
$image = [BitConverter]::ToInt32($file, $opt + 56)
$sections = $opt + [BitConverter]::ToInt16($file, $pe + 20)
$second = [BitConverter]::ToInt32($file, $sections + 40 + 12)
function Get-Place($directory) {
  $address = [BitConverter]::ToInt32($file, $directory)
  for ($s = $sections; ; $s += 40) {
    $into = $address - [BitConverter]::ToInt32($file, $s + 12)
    if ($into -ge 0 -and $into -lt [BitConverter]::ToInt32($file, $s + 16)) { return [BitConverter]::ToInt32($file, $s + 20) + $into }
  }
}

# name, does it start, where, the new number, how many bytes it has
$changes = @(
  @("nothing", $true, 0, 0x5A4D, 2),
  @("pe-elsewhere", $false, 0x3C, ($file.Length + 100), 4),
  @("pe-signature", $false, $pe, 0, 4),
  @("machine-x86", $false, ($pe + 4), 0x14C, 2),
  @("no-sections", $false, ($pe + 6), 0, 2),
  @("one-section-less", $false, ($pe + 6), ([BitConverter]::ToInt16($file, $pe + 6) - 1), 2),
  @("not-executable", $false, ($pe + 22), 0x20, 2),
  @("marked-as-dll", $false, ($pe + 22), 0x2022, 2),
  @("magic-pe32", $false, $opt, 0x10B, 2),
  @("entry-outside", $false, ($opt + 16), 0x7FFFFFF0, 4),
  @("alignment-0", $false, ($opt + 32), 0, 4),
  @("alignment-3", $false, ($opt + 32), 3, 4),
  @("alignment-below-file", $false, ($opt + 32), 0x100, 4),
  @("alignment-3-pages", $false, ($opt + 32), 0x3000, 4),
  @("file-alignment-0", $false, ($opt + 36), 0, 4),
  @("file-alignment-3", $false, ($opt + 36), 3, 4),
  @("file-alignment-256", $false, ($opt + 36), 0x100, 4),
  @("file-alignment-2-pages", $false, ($opt + 36), 0x2000, 4),
  @("windows-11.0", $false, ($opt + 48), 11, 2),
  @("windows-10.0", $true, ($opt + 48), 10, 2),
  @("image-0", $false, ($opt + 56), 0, 4),
  @("image-one-page-less", $false, ($opt + 56), ($image - 0x1000), 4),
  @("image-one-page-more", $true, ($opt + 56), ($image + 0x1000), 4),
  @("image-less-in-page", $true, ($opt + 56), ($image - 1), 4),
  @("headers-0", $false, ($opt + 60), 0, 4),
  @("headers-larger-than-file", $false, ($opt + 60), ($file.Length + 4096), 4),
  @("subsystem-0", $false, ($opt + 68), 0, 2),
  @("subsystem-17", $false, ($opt + 68), 17, 2),
  @("section-address-0", $false, ($sections + 40 + 12), 0, 4),
  @("section-one-page-later", $false, ($sections + 40 + 12), ($second + 0x1000), 4)
)
foreach ($change in $changes) {
  $name, $starts, $at, $value, $size = $change
  New-Item -ItemType Directory "damaged/$name" -Force | Out-Null
  $copy = $file.Clone()
  [Array]::Copy([BitConverter]::GetBytes([int]$value), 0, $copy, $at, $size)
  [IO.File]::WriteAllBytes("$PWD/damaged/$name/app.exe", $copy)
  Compare-Case $name $starts $(if ($starts) { 0 } else { 2 })
}
# zeros where the program starts, and in the table that Windows needs to put it at another address
$places = [ordered]@{ "zeros-at-start" = @((Get-Place ($opt + 16)), 16); "zeros-in-relocations" = @((Get-Place ($opt + 112 + 40)), [BitConverter]::ToInt32($file, $opt + 112 + 44)) }
foreach ($name in $places.Keys) {
  New-Item -ItemType Directory "damaged/$name" -Force | Out-Null
  $copy = $file.Clone()
  [Array]::Clear($copy, $places[$name][0], $places[$name][1])
  [IO.File]::WriteAllBytes("$PWD/damaged/$name/app.exe", $copy)
  # The second one starts here all the same. It is reported because the rest of such a file is hardly ever intact.
  Compare-Case $name ($name -eq "zeros-in-relocations") 2
}
# The header names another place for that table, as tools leave it that change the icons. With and without the flag that lets Windows choose the address.
foreach ($moves in $true, $false) {
  $name = if ($moves) { "relocations-elsewhere" } else { "relocations-fixed" }
  New-Item -ItemType Directory "damaged/$name" -Force | Out-Null
  $copy = $file.Clone()
  [Array]::Copy($file, $opt + 16, $copy, $opt + 112 + 40, 4)  # where the code starts
  if (-not $moves) { $copy[$opt + 70] = $copy[$opt + 70] -band 0x9F }
  [IO.File]::WriteAllBytes("$PWD/damaged/$name/app.exe", $copy)
  Compare-Case $name $true 0
}
foreach ($size in 0, 1, 64, 200, 1000) {
  New-Item -ItemType Directory "damaged/cut-$size" -Force | Out-Null
  $copy = [byte[]]::new($size)
  [Array]::Copy($file, $copy, $size)
  [IO.File]::WriteAllBytes("$PWD/damaged/cut-$size/app.exe", $copy)
  Compare-Case "cut-$size" $false 2
}

# the same for a DLL that the program loads at its start
$lib = [IO.File]::ReadAllBytes("$PWD/start/cases/withlib/lib.dll")
$pe = [BitConverter]::ToInt32($lib, 0x3C)
$opt = $pe + 24
foreach ($change in @(
    @("dll-nothing", $true, 0, 0x5A4D, 2),
    @("dll-not-executable", $false, ($pe + 22), 0x2020, 2),
    @("dll-image-one-page-more", $true, ($opt + 56), ([BitConverter]::ToInt32($lib, $opt + 56) + 0x1000), 4),
    @("dll-subsystem-0", $true, ($opt + 68), 0, 2),
    @("dll-windows-11.0", $true, ($opt + 48), 11, 2))) {
  $name, $starts, $at, $value, $size = $change
  New-Case $name start/cases/withlib
  $copy = $lib.Clone()
  [Array]::Copy([BitConverter]::GetBytes([int]$value), 0, $copy, $at, $size)
  [IO.File]::WriteAllBytes("$PWD/damaged/$name/lib.dll", $copy)
  Compare-Case $name $starts $(if ($starts) { 0 } else { 2 })
}

# settings that end too early
function Compare-Text($name, $from, $setting, $starts, $change, $result = $(if ($starts) { 0 } else { 2 })) {
  New-Case $name $from
  $path = "$PWD/damaged/$name/$setting"
  $text = [IO.File]::ReadAllText($path)
  [IO.File]::WriteAllText($path, (& $change $text))
  Compare-Case $name $starts $result
}
$half = { param($t) $t.Substring(0, $t.Length / 2) }
foreach ($setting in "app.runtimeconfig.json", "app.deps.json") {
  Compare-Text "half-$setting" dotnet/complete $setting $false $half
  Compare-Text "empty-$setting" dotnet/complete $setting $false { "" }
  Compare-Text "comment-$setting" dotnet/complete $setting $true { param($t) "// a comment`n/* and another */ $t" }
}
$settings = '<configuration><startup><supportedRuntime version="v4.0"/></startup></configuration>'
$settings | Set-Content dotnet/cases/fx/app.exe.config
Compare-Text "half-config" dotnet/cases/fx app.exe.config $false $half
Compare-Text "whole-config" dotnet/cases/fx app.exe.config $true { param($t) $t }
Compare-Text "half-manifest" start/cases/manifestfile app.exe.manifest $false $half 1  # it no longer names the runtime, and that is an error
exit $bad
