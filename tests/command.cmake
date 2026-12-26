# Runs the finished program with every option and compares the exit code and both outputs.
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)

# out and err are regular expressions for everything that the program writes there
function(expect code out err)
  execute_process(COMMAND ${PROGRAM} ${ARGN} WORKING_DIRECTORY ${RELEASES} RESULT_VARIABLE got_code
    OUTPUT_VARIABLE got_out ERROR_VARIABLE got_err ENCODING UTF8 TIMEOUT 20)
  string(REPLACE "\r" "" got_out "${got_out}")
  string(REPLACE "\r" "" got_err "${got_err}")
  if(NOT got_code STREQUAL code OR NOT got_out MATCHES "^${out}$" OR NOT got_err MATCHES "^${err}$")
    message(SEND_ERROR "rscleanpc ${ARGN}\nexit code ${got_code} instead of ${code}\n${got_out}\n${got_err}\nexpected:\n${out}\n${err}")
  endif()
  set(got_out "${got_out}" PARENT_SCOPE)
endfunction()

function(expect_wrong message)
  expect(2 "" "rscleanpc: ${message}\ntry rscleanpc --help\n" ${ARGN})
endfunction()

set(end "\nDLLs that a program loads by name while running cannot be seen here.\n")
set(clean "2 files checked for Windows 10 22H2 and later: 0 errors, 0 warnings${end}")
set(missing "error: (bad/)?app.exe will not start: vcruntime140.dll is missing\n.*2 files checked for Windows 10 22H2 and later: 1 error, 0 warnings${end}")

expect(0 "${clean}" "" good)
expect(0 "${clean}" "" good.zip)
expect(1 "${missing}" "" bad)
expect(1 "${missing}" "" bad.zip)

# text for people
set(help "usage: rscleanpc .options. FOLDER-OR-ZIP\n.*  --windows VERSION .*  --allow DLL .*  --skip PATH .*  --fail-on-warnings .*  --github .*  --version\n  --help\n.*exit code: 0 no errors, 1 errors, 2 .*\n")
expect(0 "${help}" "" --help)
expect(0 "${help}" "" good -h)
expect(0 "rscleanpc ${VERSION}\n" "" --version)

# commands that are not right
expect_wrong("no folder or zip file given")
expect_wrong("no folder or zip file given" --github)
expect_wrong("only one folder or zip file can be checked at a time" good bad)
expect_wrong("unknown option --window" --window 11 good)
expect_wrong("--windows needs a version" good --windows)
expect_wrong("--allow needs a DLL name" good --allow)
expect_wrong("--skip needs a path" good --skip)
expect_wrong("unknown Windows version 7\nknown: 1507 1511 .* 22H2 11-21H2 .* 11-25H2" --windows 7 good)
expect_wrong("no such folder does not exist" "no such folder")
expect_wrong("bad/app.exe: this is not a complete zip file. A single program can only be checked together with its folder" bad/app.exe)
file(WRITE ${RELEASES}/empty.zip "")
expect_wrong("empty.zip: this is not a complete zip file.*" empty.zip)
if(EXISTS /proc/self/mem)
  expect_wrong("/proc/self/mem: the file cannot be opened" /proc/self/mem)
endif()

# a version of Windows can be written in several ways
foreach(version "10=10 1507" "1507=10 1507" "10-1809=10 1809" "22h2=10 22H2" "11=11 21H2" "22000=11 21H2" "11-24h2=11 24H2" "26200=11 25H2")
  string(REPLACE "=" ";" version ${version})
  list(GET version 0 given)
  list(GET version 1 meant)
  expect(0 "2 files checked for Windows ${meant} and later: 0 errors, 0 warnings${end}" "" --windows ${given} good)
endforeach()

expect(0 "2 files checked for Windows 11 22H2 .*" "" good --windows 11-22H2)

foreach(dll vcruntime140 VCRUNTIME140.dll)
  expect(0 "allowed: vcruntime140.dll\n.*: 0 errors, 0 warnings${end}" "" --allow ${dll} bad)
endforeach()
expect(1 ".*allowed: dotnet .had no effect.\nallowed: vulkan-1.dll .had no effect.\n.*" "" --allow dotnet --allow vulkan-1 bad)

set(odd "schön 日本 🎉")
file(REMOVE_RECURSE ${RELEASES}/skip ${RELEASES}/warning ${RELEASES}/long "${RELEASES}/${odd}")

# copies the two files of a release to other folders
function(copy from program dll)
  configure_file(${RELEASES}/${from}/app.exe ${RELEASES}/${program}/app.exe COPYONLY)
  configure_file(${RELEASES}/${from}/own.dll ${RELEASES}/${dll}/own.dll COPYONLY)
endfunction()

copy(good skip skip)
copy(bad skip/tools skip/tools)
expect(1 ".*: 1 error, 0 warnings${end}" "" skip)
expect(0 "skipped: tools/. .2 files.\n2 files checked .*: 0 errors, 0 warnings${end}" "" --skip "tools\\*" skip)
expect(2 "skipped: own.dll .1 file.\nskipped: a.*EXE .1 file.\nnothing was checked.*" "" --skip own.dll --skip "a*.EXE" bad)

# a DLL that lies next to another program is a warning
copy(good warning/other warning/other)
copy(good warning warning/other)
expect(0 "warning: .*: 0 errors, 1 warning${end}" "" warning)
expect(1 "warning: .*: 0 errors, 1 warning${end}" "" --fail-on-warnings warning)

# the word that ends the part without annotations has to be a new one each time
set(github "::stop-commands::(rscleanpc-[0-9]+)\n.*::rscleanpc-[0-9]+::\n")
expect(0 "${github}" "" --github good)
set(first "${got_out}")
expect(0 "${github}" "" --github good)
if(got_out STREQUAL first)
  message(SEND_ERROR "the same word twice:\n${first}")
endif()
expect(1 "::error title=rsCleanPC::app.exe will not start: .*${github}" "" --github bad)

expect(0 "${clean}" "" ./skip/../good/)

# names that are not in the system's old code page, and a path that is longer than 260 characters
copy(bad "${odd}/${odd}" "${odd}/${odd}")
expect(1 "error: ${odd}/app.exe will not start: .*" "" "${odd}")
expect_wrong("${odd}/no does not exist" "${odd}/no")
string(REPEAT "a-long-name-" 8 long)
set(long "${long}/${long}/${long}/${long}")
copy(good "long/${long}" "long/${long}")
expect(0 "${clean}" "" long)
expect(0 "${clean}" "" "long/${long}")
