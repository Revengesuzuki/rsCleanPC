# Small programs that do or do not start on a Windows without the Visual C++ runtime.
# .github/workflows/windows.yml starts them in a container and compares that with rscleanpc.
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(start LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CASES ${CMAKE_BINARY_DIR}/cases)

# case(name runtime [sources...]) puts app.exe into cases/name
function(case name runtime)
  add_executable(${name} app.cpp)
  set_target_properties(${name} PROPERTIES OUTPUT_NAME app MSVC_RUNTIME_LIBRARY ${runtime} RUNTIME_OUTPUT_DIRECTORY "${CASES}/${name}$<0:>")
endfunction()

case(static MultiThreaded)
case(dynamic MultiThreadedDLL)
case(debug MultiThreadedDebugDLL)

set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP ON)
include(InstallRequiredSystemLibraries)
case(shipped MultiThreadedDLL)
add_custom_command(TARGET shipped POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} ${CASES}/shipped)

# the workflow puts an old runtime next to this one
case(oldruntime MultiThreadedDLL)
target_compile_definitions(oldruntime PRIVATE USE_MUTEX)

# lib.dll with both functions, and an older one that lacks the second
foreach(which new old)
  add_library(lib_${which} SHARED lib.cpp)
  set_target_properties(lib_${which} PROPERTIES OUTPUT_NAME lib MSVC_RUNTIME_LIBRARY MultiThreaded RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/${which}$<0:>"
                                                ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/${which}$<0:>")
endforeach()
target_compile_definitions(lib_new PRIVATE WITH_SECOND)

foreach(name withlib nolib oldlib wronglib subfolder delayed)
  case(${name} MultiThreaded)
  target_compile_definitions(${name} PRIVATE USE_LIB)
  target_link_libraries(${name} lib_new)
  add_dependencies(${name} lib_old)
endforeach()
target_link_options(delayed PRIVATE /DELAYLOAD:lib.dll)
target_link_libraries(delayed delayimp)
add_custom_command(TARGET withlib POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:lib_new> ${CASES}/withlib)
add_custom_command(TARGET oldlib POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:lib_old> ${CASES}/oldlib)
add_custom_command(TARGET subfolder POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${CASES}/subfolder/lib COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:lib_new> ${CASES}/subfolder/lib)

# lib.dll passes its functions on to middle.dll, and that one to last.dll, which is the lib.dll with both functions,
# not there, or the old one. In passeddots it is last.part.dll, which Windows does not find because of the dot.
function(passes output target)
  file(WRITE ${CMAKE_BINARY_DIR}/${output}.def "EXPORTS\n ?first@@YAHXZ=${target}.?first@@YAHXZ\n ?second@@YAHXZ=${target}.?second@@YAHXZ\n")
  add_library(${output} SHARED ${CMAKE_BINARY_DIR}/empty.cpp ${CMAKE_BINARY_DIR}/${output}.def)
  set_target_properties(${output} PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreaded RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/passed$<0:>" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/passed$<0:>")
endfunction()
file(WRITE ${CMAKE_BINARY_DIR}/empty.cpp "")
passes(passes_first middle)
passes(passes_middle last)
passes(passes_dots last.part)
foreach(name passed passedgone passedold passeddots)
  case(${name} MultiThreaded)
  target_compile_definitions(${name} PRIVATE USE_LIB)
  target_link_libraries(${name} lib_new)
  add_dependencies(${name} lib_old passes_first passes_middle passes_dots)
  add_custom_command(TARGET ${name} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:passes_first> ${CASES}/${name}/lib.dll)
endforeach()
foreach(name passed passedgone passedold)
  add_custom_command(TARGET ${name} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:passes_middle> ${CASES}/${name}/middle.dll)
endforeach()
add_custom_command(TARGET passeddots POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:passes_dots> ${CASES}/passeddots/middle.dll)
add_custom_command(TARGET passed POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:lib_new> ${CASES}/passed/last.dll)
add_custom_command(TARGET passedold POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:lib_old> ${CASES}/passedold/last.dll)
add_custom_command(TARGET passeddots POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:lib_new> ${CASES}/passeddots/last.part.dll)

# the workflow puts an x86 version.dll next to this x64 program, and an x86 lib.dll next to wronglib
case(wrongsystem MultiThreaded)
target_compile_definitions(wrongsystem PRIVATE USE_VERSION)
target_link_libraries(wrongsystem version)

# These arm64 programs read a number from data.dll. The workflow builds that DLL for x86 and x64, with only the number and with a function too.
if(CMAKE_GENERATOR_PLATFORM STREQUAL ARM64)
  add_library(value SHARED advice.cpp)
  target_compile_definitions(value PRIVATE DATA)
  set_target_properties(value PROPERTIES OUTPUT_NAME data MSVC_RUNTIME_LIBRARY MultiThreaded RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/value$<0:>")
  foreach(name data_x86 data_x64 code_x86 code_x64)
    case(${name} MultiThreaded)
    target_compile_definitions(${name} PRIVATE USE_VALUE)
    target_link_libraries(${name} value)
  endforeach()
endif()

# Functions of Windows. The container is Server 2022, which has the first one. It lacks the second one, and the whole API set of the third.
foreach(line "function22 kernel32 CreatePseudoConsole" "function25 kernel32 BuildIoRingWriteFile" "set25 api-ms-win-core-ioring-l1-1-0 CreateIoRing")
  separate_arguments(line)
  list(GET line 0 name)
  list(GET line 1 dll)
  list(GET line 2 function)
  file(WRITE ${CMAKE_BINARY_DIR}/${name}.def "LIBRARY ${dll}\nEXPORTS\n ${function}\n")
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/${name}.lib COMMAND ${CMAKE_AR} /nologo /machine:x64 /def:${CMAKE_BINARY_DIR}/${name}.def /out:${CMAKE_BINARY_DIR}/${name}.lib DEPENDS ${CMAKE_BINARY_DIR}/${name}.def)
  add_custom_target(${name}_lib DEPENDS ${CMAKE_BINARY_DIR}/${name}.lib)
  case(${name} MultiThreaded)
  target_compile_definitions(${name} PRIVATE USE_FUNCTION=${function})
  target_link_libraries(${name} ${CMAKE_BINARY_DIR}/${name}.lib)
  add_dependencies(${name} ${name}_lib)
endforeach()

# A DLL without code, which needs the runtime only when it is loaded like a normal one. app.exe tries both.
case(dataonly MultiThreaded)
target_compile_definitions(dataonly PRIVATE USE_DATA)
add_library(data SHARED ${CMAKE_BINARY_DIR}/empty.cpp)
set_target_properties(data PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL RUNTIME_OUTPUT_DIRECTORY "${CASES}/dataonly$<0:>")

# A program in the style of Visual C++ 2008. Windows has msvcr90.dll in WinSxS.
file(WRITE ${CMAKE_BINARY_DIR}/msvcr90.def "LIBRARY msvcr90\nEXPORTS\n _encoded_null\n")
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/msvcr90.lib COMMAND ${CMAKE_AR} /nologo /machine:x64 /def:${CMAKE_BINARY_DIR}/msvcr90.def /out:${CMAKE_BINARY_DIR}/msvcr90.lib DEPENDS ${CMAKE_BINARY_DIR}/msvcr90.def)
add_custom_target(msvcr90_lib DEPENDS ${CMAKE_BINARY_DIR}/msvcr90.lib)
foreach(name sidebyside manifestfile nomanifest beside90 folder90)
  case(${name} MultiThreaded)
  target_compile_definitions(${name} PRIVATE USE_MSVCR90)
  target_link_libraries(${name} ${CMAKE_BINARY_DIR}/msvcr90.lib)
  add_dependencies(${name} msvcr90_lib)
endforeach()
target_link_options(sidebyside PRIVATE "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.VC90.CRT' version='9.0.21022.8' processorArchitecture='amd64' publicKeyToken='1fc8b3b9a1e18e3b'")
# the same manifest as a file, and without any
target_link_options(manifestfile PRIVATE /MANIFEST:NO)
foreach(name nomanifest beside90 folder90)
  target_link_options(${name} PRIVATE /MANIFEST:NO)
endforeach()
file(WRITE ${CASES}/manifestfile/app.exe.manifest "<?xml version='1.0' encoding='UTF-8' standalone='yes'?>
<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'><dependency><dependentAssembly>
<assemblyIdentity type='win32' name='Microsoft.VC90.CRT' version='9.0.21022.8' processorArchitecture='amd64' publicKeyToken='1fc8b3b9a1e18e3b'/>
</dependentAssembly></dependency></assembly>
")

# beside90 has msvcr90.dll next to it and no manifest. In folder90 it is a private copy in the folder Microsoft.VC90.CRT,
# with a version that WinSxS does not have. The workflow puts the DLL into both.
set(vc90 "<assemblyIdentity type='win32' name='Microsoft.VC90.CRT' version='9.0.50000.1' processorArchitecture='amd64' publicKeyToken='1fc8b3b9a1e18e3b'/>")
file(WRITE ${CASES}/folder90/app.exe.manifest "<?xml version='1.0' encoding='UTF-8' standalone='yes'?>
<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'><dependency><dependentAssembly>${vc90}</dependentAssembly></dependency></assembly>
")
file(WRITE ${CASES}/folder90/Microsoft.VC90.CRT/Microsoft.VC90.CRT.manifest "<?xml version='1.0' encoding='UTF-8' standalone='yes'?>
<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'>${vc90}<file name='msvcr90.dll'/></assembly>
")
