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

set(end "\noldest Windows: Windows 10 1607 with its updates, or an older one that was not looked at.\nDLLs that a program loads by name while running cannot be seen here.\n")
set(clean "2 files checked for Windows 10 22H2 and later: 0 errors, 0 warnings${end}")
set(missing "error: (bad/)?app.exe will not start: vcruntime140.dll is missing\n.*2 files checked for Windows 10 22H2 and later: 1 error, 0 warnings${end}")

expect(0 "${clean}" "" good)
expect(0 "${clean}" "" good.zip)
expect(0 "${clean}" "" good.msi)

# an earlier release
string(REPLACE "DLLs that a program loads" "compared with good.msi:\n  no difference.*\nDLLs that a program loads" same "${clean}")
expect(0 "${same}" "" --since good.msi good)
expect(1 ".*compared with good.zip:\n  new: .*app.exe will not start: vcruntime140.dll is missing\n.*" "" --since good.zip bad)
expect(0 ".*compared with bad:\n  no longer: app.exe will not start: .*" "" good --since bad)
expect_wrong("no-such.zip does not exist" --since no-such.zip good)
expect_wrong("--since needs a folder, zip file or .msi" good --since)
expect(1 "${missing}" "" bad)
file(READ ${CMAKE_CURRENT_LIST_DIR}/../README.md readme)
string(REPLACE "\r" "" readme "${readme}")
string(FIND "${readme}" "rscleanpc app-1.2.zip\n${got_out}```" at)
if(at EQUAL -1)
  message(SEND_ERROR "the example in README.md is not what rscleanpc prints:\n${got_out}")
endif()
expect(1 "${missing}" "" bad.zip)

# --help is compared with help.txt, so that every change of a sentence is read. What it says is compared with the program.
execute_process(COMMAND ${PROGRAM} --help OUTPUT_VARIABLE help)
string(REPLACE "\r" "" help "${help}")
file(READ ${CMAKE_CURRENT_LIST_DIR}/help.txt written)
string(REPLACE "\r" "" written "${written}")
if(NOT help STREQUAL written)
  message(SEND_ERROR "--help is not what tests/help.txt says:\n${help}")
endif()
file(READ ${CMAKE_CURRENT_LIST_DIR}/../src/main.cpp source)
string(REGEX MATCHALL "\n  --[a-z-]+" told "${help}")
string(REGEX MATCHALL "a == \"--[a-z-]+" known "${source}")
list(TRANSFORM told REPLACE "[^-]*(--.*)" "\\1")
list(TRANSFORM known REPLACE ".*\"" "")
list(SORT told)
list(SORT known)
if(NOT told STREQUAL known)
  message(SEND_ERROR "options in --help: ${told}\noptions in main.cpp: ${known}")
endif()
string(REGEX MATCH "such as ([^,]+), ([^ ]+) .default.,[ \n]+([^,]+), ([^ ]+) or a build number" versions "${help}")
foreach(version ${CMAKE_MATCH_1} ${CMAKE_MATCH_2} ${CMAKE_MATCH_3} ${CMAKE_MATCH_4})
  expect(0 "2 files checked for .*" "" --windows ${version} good)
  if(version STREQUAL CMAKE_MATCH_2)
    set(with_default "${got_out}")
  endif()
endforeach()
expect(0 "${clean}" "" good)
if(NOT got_out STREQUAL "${with_default}")
  message(SEND_ERROR "the default is not the version that --help names")
endif()
expect(0 "usage: .*" "" --help)
expect(0 "usage: .*" "" good -h)
expect(0 "rscleanpc ${VERSION}\n" "" --version)

# commands that are not right
expect_wrong("no folder, zip file or .msi given")
expect_wrong("no folder, zip file or .msi given" --github)
expect_wrong("only one folder, zip file or .msi can be checked at a time" good bad)
expect_wrong("unknown option --window" --window 11 good)
expect_wrong("--windows needs a version" good --windows)
expect_wrong("--allow needs a DLL name" good --allow)
expect_wrong("--skip needs a path" good --skip)
expect_wrong("unknown Windows version 7\nknown: 1507 1511 .* 22H2 11-21H2 .* 11-25H2" --windows 7 good)
foreach(newer 11-26H1 26h2 11-26H2 26300 29999)
  expect_wrong("Windows ${newer} is newer than the list of its DLLs, which ends with 11-25H2. Use --windows 11-25H2" --windows ${newer} good)
endforeach()
foreach(never 11-99 11-24H9 19046 99 10-26H2 11-26H20 263000 11-26x2 26h3 a6h2 2ah2 24H2 25h2)
  expect_wrong("unknown Windows version ${never}\nknown: .* 11-25H2" --windows ${never} good)
endforeach()
expect_wrong("no such folder does not exist" "no such folder")
expect_wrong("bad/app.exe: this is neither a complete zip file nor an .msi. A single program can only be checked together with its folder" bad/app.exe)
file(WRITE ${RELEASES}/empty.zip "")
expect_wrong("empty.zip: this is neither a complete zip file nor an .msi.*" empty.zip)
if(EXISTS /proc/self/mem)
  expect_wrong("/proc/self/mem: the file cannot be opened" /proc/self/mem)
endif()
# Linux says that this one has 4096 bytes, and gives a few
if(EXISTS /sys/kernel/uevent_seqnum)
  expect_wrong("/sys/kernel/uevent_seqnum: the file cannot be read" /sys/kernel/uevent_seqnum)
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

# what comes from the command line cannot begin a line of its own, because GitHub would take some of them for a command
expect(2 "" "rscleanpc: unknown Windows version x\\?::error::y\nknown: .*" --windows "x\n::error::y" good)
expect_wrong("no\\?::error::y does not exist" "no\n::error::y")

if(UNIX)
  # links that lead to each other or to nothing are no files, and the rest is checked
  copy(good links links)
  file(CREATE_LINK b.dll ${RELEASES}/links/a.dll SYMBOLIC)
  file(CREATE_LINK a.dll ${RELEASES}/links/b.dll SYMBOLIC)
  file(CREATE_LINK /no/such.dll ${RELEASES}/links/gone.dll SYMBOLIC)
  file(CREATE_LINK /no/such.txt ${RELEASES}/links/gone.txt SYMBOLIC)
  file(CREATE_LINK . ${RELEASES}/links/again SYMBOLIC)
  expect(0 "${clean}" "" links)

  # nothing would ever come out of it
  file(REMOVE ${RELEASES}/pipe.zip)
  execute_process(COMMAND mkfifo ${RELEASES}/pipe.zip)
  expect_wrong("pipe.zip is neither a folder nor a file" pipe.zip)

  # nobody sees the report then, so it is no success
  if(EXISTS /dev/full)
    execute_process(COMMAND ${PROGRAM} good WORKING_DIRECTORY ${RELEASES} OUTPUT_FILE /dev/full ERROR_VARIABLE got_err RESULT_VARIABLE got TIMEOUT 20)
    if(NOT got EQUAL 2 OR NOT got_err MATCHES "the report cannot be written")
      message(SEND_ERROR "full disk: ${got} ${got_err}")
    endif()
  endif()
endif()
