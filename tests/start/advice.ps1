# Follows the advice in the reports for some DLLs, and starts the result on a Windows without the Visual C++ runtime.
# The job "start" in .github/workflows/windows.yml runs this after its own programs.
# SPDX-License-Identifier: GPL-3.0-or-later
$PSNativeCommandUseErrorActionPreference = $false
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object { if ($_ -match "^([^=]+)=(.*)$") { Set-Item "env:$($Matches[1])" $Matches[2] } }
$cases = New-Item -ItemType Directory advice/cases -Force
$redist = "$($env:VCToolsRedistDir)x64"
$bad = 0

function Build($name, [string[]]$options, [string[]]$link = "/SUBSYSTEM:CONSOLE") {
  $folder = New-Item -ItemType Directory "$cases/$name"
  $text = & cl /nologo /O1 @options tests/start/advice.cpp "/Fo$folder\" "/Fe$folder\app.exe" /link @link 2>&1 | Out-String
  if ($LASTEXITCODE) { $script:bad++; "$name cannot be built: $text" }
  Remove-Item "$folder/*" -Exclude app.exe
}
function Ship($from, $to, $files) {
  Copy-Item "$cases/$from" "$cases/$to" -Recurse
  Copy-Item $files "$cases/$to"
}

$runtime = "$redist/Microsoft.VC143.CRT/*.dll"
Build openmp "/MT", "/openmp", "/DUSE_OPENMP"
Ship openmp openmp_ship "$redist/Microsoft.VC143.OpenMP/vcomp140.dll"
Build openmp_llvm "/MT", "/openmp:llvm", "/DUSE_OPENMP"
Build cli "/MD", "/clr", "/std:c++20", "/DUSE_CLI"
Ship cli cli_ship $runtime
$winmd = (Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\UnionMetadata" -Recurse -Filter Windows.winmd | Where-Object DirectoryName -notmatch Facade | Select-Object -Last 1).DirectoryName
Build cx "/MD", "/EHsc", "/ZW", "/AI$winmd", "/AI$($env:VCToolsInstallDir)lib\x86\store\references", "/DUSE_CX"
Ship cx cx_ship $runtime
# the SDK has no p2p.lib any more
"LIBRARY p2p.dll`nEXPORTS`n PeerGroupStartup" | Set-Content advice/p2p.def
lib /nologo /machine:x64 /def:advice/p2p.def /out:advice/p2p.lib | Out-Null
Build p2p "/MT", "/DUSE_P2P" "advice/p2p.lib"
Build p2p_later "/MT", "/DUSE_P2P", "/DDELAYED" "advice/p2p.lib", "delayimp.lib", "/DELAYLOAD:p2p.dll"
$java = $env:JAVA_HOME_17_X64
Build java "/MT", "/DUSE_JVM", "/I$java\include", "/I$java\include\win32" "$java\lib\jvm.lib"
Copy-Item "$cases/java" "$cases/java_server" -Recurse
Copy-Item "$cases/java" "$cases/java_both" -Recurse

# the program asks for two DLLs of the runtime, and one of them for a third
Build cpp "/MD", "/EHsc", "/d2FH4-", "/DUSE_CPP"
$crt = "$redist/Microsoft.VC143.CRT"
Ship cpp cpp_two "$crt/msvcp140.dll", "$crt/vcruntime140.dll"
Ship cpp cpp_three "$crt/msvcp140.dll", "$crt/vcruntime140.dll", "$crt/vcruntime140_1.dll"

# in which folder Windows looks for what a plugin needs
$text = & cl /nologo /LD /MD /O1 /DPLUGIN tests/start/advice.cpp /Foadvice/plugin.obj /Feadvice/plugin.dll 2>&1 | Out-String
if ($LASTEXITCODE) { $bad++; $text }
foreach ($kind in "plain", "altered") {
  Build $kind "/MT", "/DUSE_PLUGIN", $(if ($kind -eq "altered") { "/DALTERED" } else { "/DPLAIN" })
  New-Item -ItemType Directory "$cases/$kind/plugins" | Out-Null
  Copy-Item advice/plugin.dll "$cases/$kind/plugins"
  Ship $kind "${kind}_program" "$crt/vcruntime140.dll"
  Copy-Item "$cases/$kind" "$cases/${kind}_beside" -Recurse
  Copy-Item "$crt/vcruntime140.dll" "$cases/${kind}_beside/plugins"
}

# a DLL for x86 that has only data, which an x64 program imports from. Then with a function, and with one that Windows calls first.
$x86 = "$($env:VCToolsInstallDir)bin/Hostx64/x86/cl.exe"
& $x86 /nologo /c /DDATA tests/start/advice.cpp /Foadvice/data.obj
& $x86 /nologo /c /DDATA /DCODE tests/start/advice.cpp /Foadvice/code.obj
"data", "data_code", "data_start" | ForEach-Object { New-Item -ItemType Directory "advice/$_" -Force | Out-Null }
link /nologo /DLL /NOENTRY /NODEFAULTLIB /MACHINE:X86 /OUT:advice/data/data.dll advice/data.obj
link /nologo /DLL /NOENTRY /NODEFAULTLIB /MACHINE:X86 /OUT:advice/data_code/data.dll advice/code.obj
link /nologo /DLL /ENTRY:start /NODEFAULTLIB /MACHINE:X86 /OUT:advice/data_start/data.dll advice/code.obj
"LIBRARY data.dll`nEXPORTS`n value DATA" | Set-Content advice/value.def
lib /nologo /machine:x64 /def:advice/value.def /out:advice/value.lib | Out-Null
Build data "/MT", "/DUSE_DATA" "advice/value.lib"
"data_code", "data_start" | ForEach-Object { Ship data $_ "advice/$_/data.dll" }
Copy-Item advice/data/data.dll "$cases/data"

# is there a way to /MT that the reports leave out?
foreach ($option in "/clr", "/ZW") {
  $text = & cl /nologo /c /MT $option "/AI$winmd" "/AI$($env:VCToolsInstallDir)lib\x86\store\references" "/D$(if ($option -eq "/ZW") { "USE_CX" } else { "USE_CLI" })" tests/start/advice.cpp /Foadvice/refused.obj 2>&1 | Out-String
  "$option with /MT, result ${LASTEXITCODE}: $text"
  if ($text -notmatch "D8016") { $bad++ }
}
if ($bad) { exit 1 }

# name = does it start, exit code of rscleanpc, what the report says
$expected = [ordered]@{
  openmp = "fails 1", "There is no static version of vcomp140.dll"; openmp_ship = "starts 0", "0 errors, 0 warnings"
  openmp_llvm = "fails 1", "Build with /openmp instead"
  cli = "fails 1", "C\+\+/CLI does not allow /MT"; cli_ship = "starts 0", "0 errors, 0 warnings"
  cx = "fails 1", "There is no static version of vccorlib140.dll"; cx_ship = "starts 0", "0 errors, 0 warnings"
  p2p = "fails 0", "/DELAYLOAD"; p2p_later = "starts 0", "--allow p2p.dll"
  java = "fails 1", "PATH"; java_server = "fails 1", "PATH"; java_both = "starts 1", "PATH"
  cpp = "fails 1", "together with vcruntime140_1.dll, which msvcp140.dll needs"; cpp_two = "fails 1", "msvcp140.dll -> vcruntime140_1.dll"; cpp_three = "starts 0", "0 errors, 0 warnings"
  plain = "fails 0", "next to the program and next to plugins/plugin.dll"; plain_program = "starts 0", "0 errors, 0 warnings"; plain_beside = "fails 0", "0 errors, 0 warnings"
  altered = "fails 0", "next to the program and next to plugins/plugin.dll"; altered_program = "fails 0", "0 errors, 0 warnings"; altered_beside = "starts 0", "0 errors, 0 warnings"
  data = "starts 0", "0 errors, 0 warnings"; data_code = "fails 1", "data.dll is for x86, not for x64"; data_start = "fails 1", "data.dll is for x86, not for x64"
}
@'
@echo off
setlocal enabledelayedexpansion
if exist C:\Windows\System32\vcruntime140.dll echo RUNTIME PRESENT
set "OLD=%PATH%"
for /d %%d in (C:\cases\*) do (
  set "PATH=!OLD!"
  if %%~nxd==java_server set "PATH=!OLD!;C:\java\bin\server"
  if %%~nxd==java_both set "PATH=!OLD!;C:\java\bin\server;C:\java\bin"
  %%d\app.exe >nul 2>&1
  echo %%~nxd !errorlevel!
)
'@ | Set-Content "$cases/run.cmd"
$output = docker run --rm -v "${cases}:C:\cases" -v "${java}:C:\java:ro" mcr.microsoft.com/windows/servercore:ltsc2022 cmd /c C:\cases\run.cmd
if ($output -match "RUNTIME PRESENT") { throw "this container is not a clean Windows" }
foreach ($name in $expected.Keys) {
  $code = [int](($output | Where-Object { $_ -match "^$name " }) -split " ")[1]
  $text = & build/Release/rscleanpc.exe "$cases/$name" | Out-String
  $got = $(if ($code -eq 0) { "starts" } else { "fails" }) + " $LASTEXITCODE"
  $right = $got -eq $expected[$name][0] -and $text -match $expected[$name][1]
  if (-not $right) { $bad++ }
  "{0,-12} {1,-9} expected {2,-9} code 0x{3:X8}{4}" -f $name, $got, $expected[$name][0], $code, $(if ($right) { "" } else { "  WRONG" })
  $text
}
exit $bad
