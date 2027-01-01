# rsCleanPC plan

Written 25 December 2026. The dates were changed on 31 December: what is still open until 1 January 2027, only audits and corrections from 2 to 4 January, and the last README on 5 January at the latest. Everything ends on 7 January at 00:00. Later on the same day the versions were planned anew, see "Versions 1 to 3".

Status, 25 December: steps 1 to 4 are done. The two rival tools were run on the same releases, and the result is to go on. The second sample was measured, and what it showed was fixed in 0.1.3. Its warnings were checked one by one after that, and what they showed was fixed in 0.1.4. Since 0.1.5 the .NET version that a program asks for is checked too, see ".NET programs". The third sample had no wrong error, but it had files that could not be read, and that is fixed in 0.1.6. The fourth sample was made only of games. It had no wrong error either, but wrong warnings for Unreal packages, fixed in 0.1.7. On 26 December the code and these documents were read again from start to end, and a fifth sample had only zips over 500 MB, see "Second audit" and "Fifth sample". The fixes are in 0.1.8. On the same day files were taken out of 100 clean packages to see what is not noticed, and 60 more large zips were checked. That showed that nothing was said about missing files of .NET programs, which 0.1.9 does. 0.1.10 does it for programs for .NET Framework as well, see "DLLs of programs for .NET Framework", and no longer warns about DLLs that `.deps.json` lists and nothing uses. On the same day 0.1.9 and 0.1.10 were compared on 200 releases without .NET, and the README, the help and the Action were read as somebody who has never seen the project. What that showed is fixed in 0.1.11, see "What a newcomer runs into". Also on 26 December the code that reads files was tried with files made to break it, and 0.1.11 on 220 .NET, arm64 and x86 releases. 0.2.0 has the fixes and checks arm64, see "Hostile files" and "arm64". After that, three rounds with 163 plugins and other releases without a program showed that missing DLLs were errors there although the program that loads the plugin brings them. They are warnings since 0.3.0, see "Plugins without their program". 0.3.1 fixes what was found by changing the new code on purpose and by more hostile files, see "What the tests do not notice". 0.3.2 fixes the two mistakes that showed up when the rest of the code was changed in the same way. 0.3.3 reads long paths on Windows, which a test for `main.cpp` showed. 0.3.4 has a fix for the action, see "action.yml", and was run on 300 releases that had never been looked at, with no wrong error and no wrong warning. 0.3.5 corrects the advice in the reports, see "What the makers say". 0.3.6 corrects more of it, after the advice was followed on a real Windows, see "The advice on a real Windows". 0.3.7 corrects what showed up when every piece of advice was followed on 205 new releases, see "Is the advice right?". 0.3.8 corrects the reasons in the reports, a wrong warning about plugins and a wrong error about games made with Unreal Engine 4, see "Is the reason right?". 0.3.9 corrects the lines under "not checked", see "Are the notes right?". 0.3.10 corrects what showed up when 120 errors and warnings were read one by one, see "Are the errors and warnings right?". 0.3.11 corrects what the other 125 and 100 from new releases showed. 0.3.12 notices damaged files, see "Damaged files". On 10 January the two rival tools are looked at again. What has never been tried is starting programs on a clean Windows 10 or 11 desktop, only on Windows Server.

Will your Windows build start on a PC that has never seen Visual Studio?

## Decision

Go, with a narrow scope. No maintained tool was found that reads a whole release folder on Linux, knows which DLLs a clean Windows has, fails the build when the Visual C++ runtime is missing, and compares runtime versions.

Two small tools from December 2026 come close. They are called A and B here, because what follows is about their mistakes too. They were run on the same releases, see "Comparison with the two closest tools" below.

| Tool | What it covers | What it leaves open |
|---|---|---|
| tool A | Whole folder, runs on Linux, exit code 1, has an Action | A missing Visual C++ runtime is information only and a debug runtime is a warning. No runtime version check. Made for Steam builds. |
| tool B | Static, exit code 1 | Takes named files, not a folder. On Windows it also looks in the current PC's System32. No runtime version check. |
| delvewheel | Good Windows DLL list, "runtime too old" rule | Python wheels only. |
| dependency_runner | Runs on Linux | Needs a copy of a real Windows folder. No failing exit code found. |
| checkdll, dll-resolution-explainer, WinDepends | Inspect the current PC | A developer's PC already has the missing file. |

The table comes from reading their READMEs and source on 25 December.

## Trial

A throwaway C++ probe read 150 Windows zip releases, picked at random (fixed seed) from the 1,650 GitHub zip releases in Scoop's Main and Extras lists. 142 could be analysed. Six were too large or failed to download, and two had no Windows binaries.

| Result | Releases |
|---|---|
| An exe needs the Visual C++ runtime to start, and the DLL is not in the package | 28 of 142 |
| Same, with no runtime installer in the package and no mention in the README or bundled docs | 24 of 142 |
| Ships a runtime older than the toolset that built its files | 4 of 142, none confirmed as broken |
| Debug runtime needed at start | 0 |

Seven of the 28 were read again with objdump and matched.

Limits of the trial:

- Nothing was run on a clean Windows. "Missing" means the DLL is neither in the package nor in the Windows list.
- "An exe" can be a helper, not the main program.
- Only the README and the files in the zip were searched for a mention, not websites or release notes.
- Scoop leans towards command line tools, so 17% is not a rate for all Windows software.
- The version check found no confirmed crash. It stays a warning unless the evidence is stronger.

False alarms seen in the trial:

- A DLL list that starts at Windows 7 reported missing DLLs at start in 40 releases. With a Windows 10 list it was 4, and one of those was still wrong.
- `icu.dll` and `bthprops.cpl` are part of Windows but were not in the list (8 releases, 1 of them at start).
- API set names (`api-ms-win-*`) were looked up in the package. Windows 10 does not load them from there.

All three causes now have a test in `tests/test_windows_list.cpp` or `tests/test_check.cpp`.

## Version 0.1

Input: a folder or a zip file. Output: text, and GitHub annotations in the Action. Exit code 1 for errors, 2 when a file could not be read or there was nothing to check, 0 otherwise. Warnings only count with `--fail-on-warnings`.

Errors:

- a DLL needed at start that is neither in the package nor in the chosen Windows version, including the Visual C++ runtime
- a debug runtime import, unless the package has those DLLs (then a warning, because nobody may ship them)
- a packaged `msvcp140.dll` up to 14.37 next to a file that locks a `std::mutex` built with toolset 14.40 or later
- a packaged DLL that lacks a function another packaged file imports from it
- a packaged DLL built for the wrong processor
- a DLL needed at start that is only in a folder where Windows will not look for it
- a published .NET program without its own DLL, its `.runtimeconfig.json` or a part of the .NET that it brings, since 0.1.9

Warnings:

- the same problems in delay-loaded DLLs or in files no exe needs at start
- the same, when a different program lies next to that DLL. It may start this one with its own folder as the current folder or in PATH, and Windows searches both. The `_internal` folder of a PyInstaller program counts too.
- a packaged runtime older than the one that comes with the toolset of a file that uses it
- a runtime installer of the right version and processor in the package, because nothing shows that the user runs it. Since 0.1.7 it is only a note when a program in the package names that installer.
- a DLL that only some Windows versions or editions have
- the problems of a program whose file does not end in `.exe`, `.com` or `.scr`, since 0.1.8. It may be data, see the fifth sample.
- a DLL that the `.deps.json` of a .NET program lists and that is nowhere in the package, since 0.1.9. Since 0.1.10 only if a .NET file in the package refers to it or calls it.
- a DLL that a program for .NET Framework refers to and that is neither in the package nor part of .NET Framework, since 0.1.10
- a .NET program that needs another .NET than the one Windows has turned on
- `msvcr80.dll` or `msvcr90.dll` in a program whose manifest asks for them, because Windows Server 2022 has them in WinSxS and other versions probably do

A package without any exe is treated as a library or plugin, and each of its DLLs counts as a starting point. Since 0.3.0 a missing DLL is a warning there, unless it is a runtime.

Each finding names the file, the DLL, the importing chain from the exe, and the fix (static runtime, or which DLL to ship). A project that documents the requirement can allow it by name.

Reported as "not checked", never as passed: DLLs loaded by name while running, .NET P/Invoke, DLLs that only hold icons or texts and lack a DLL of their own, unknown API sets, plugins that use DLLs from another folder of the package, missing .NET DLLs that only a library refers to, whether Windows itself has every function that is used, files built by linkers that do not record a toolset version, and installers.

## Windows DLL list

Generated by `tools/make_windows_list` from Winbindex (GPL-3.0), using only the records taken from Windows install images. It has 3,931 names and, for each one, the Windows builds from 10 1507 to 11 25H2 that include it. Default target: Windows 10 22H2 and later.

delvewheel's list (MIT) was the cross-check. For Windows 10 the two agree on all 1,422 x64 names and all 1,226 x86 names. 45 and 30 of them are gone from newer Windows 11 builds, so rsCleanPC treats those as present on some versions only.

Not covered: Windows Server and N editions. For arm64 the names of x64 are used since 0.2.0, see "arm64".

## Order of work

1. Done on 25 December: PE reader with bounds checks, fuzzed with damaged files; the list generator. See the results below.
2. Done on 25 December: resolution rules, findings, exit codes, the `rscleanpc` command. See the results below.
3. Done on 25 December: a DLL needed at start that is only in another folder is an error; zip input, Action, README, 0.1.0. See the results below. Tools A and B were run on the same releases, also on 25 December.
4. Done on 25 December: a second random sample that was not used while writing the rules; the runtime version rule; fixes.
5. Done on 31 December: tools A and B again, see "The two tools on releases that nobody had seen".
6. Done on 25 December: .NET programs, see below. The third sample showed the need for one more improvement, reading zip files with Deflate64. It is in 0.1.6.
7. Done on 26 December: a fourth sample made only of games, see below, and reading manifests that are a separate file. Both are in 0.1.7.
8. Done on 26 December: a second audit, a sample of zips over 500 MB, and `--skip`. All in 0.1.8.
9. Done on 26 December: 60 more zips over 500 MB, files taken out of clean packages, and the rule for .NET files, in 0.1.9.
10. Done on 26 December: the rule for programs for .NET Framework, a more careful one for `.deps.json`, and a third audit, in 0.1.10.
11. Done on 26 December: 0.1.9 against 0.1.10 on releases without .NET, and what a newcomer runs into, in 0.1.11.
12. Done on 26 December: hostile files, the first run on .NET, arm64 and 32-bit releases, and support for arm64, in 0.2.0.
13. Open: 1.0.0, 2.0.0 and 3.0.0, see "Versions 1 to 3".

Results of step 1:

- The reader and llvm-readobj 18 gave the same imports and exports for 2,324 of 2,325 files from the trial releases. llvm-readobj could not read the last one. 86 of the 2,325 are 16-bit files that neither accepts.
- Five minutes of libFuzzer on two cores (1.7 million runs) with the address and undefined behaviour sanitizers found no crash or hang.
- A file cut short at any byte is either reported as damaged or gives the full result.

Results of step 2, on the 142 releases of the trial:

- 30 releases have errors, 31 errors in total: 28 releases lack the Visual C++ runtime, and two contain a Cygwin or MSYS2 program without its DLLs.
- All 31 were confirmed with llvm-readobj, a file search and delvewheel's list: the program imports the DLL, it is not next to the program, and it is not part of Windows. The Cygwin and MSYS2 cases are probably intended, because those programs are made for that environment.
- 13 releases have warnings, 17 in total.
- The rules were adjusted on these same releases, so this is not an independent measurement. The second sample is for that.
- Three kinds of warning turned out to be unreliable and were removed: plugins that use DLLs from other folders, modules that delay-load the program hosting them, and `concrt140.dll` named by `msvcp140.dll`.

Real Windows check, run once on 25 December (1 minute 26 seconds, started by hand in `windows.yml`): small programs were started in a Windows Server Core 2022 container that has no `vcruntime140.dll`, and rscleanpc checked the same folders. The last eight rows were added later.

| Program | Windows | rscleanpc |
|---|---|---|
| static runtime | starts | no errors |
| dynamic runtime, not shipped | 0xC0000135 | error |
| dynamic runtime, shipped | starts | no errors |
| debug runtime | 0xC0000135 | error |
| own DLL shipped | starts | no errors |
| own DLL missing | 0xC0000135 | error |
| own DLL without a needed function | 0xC0000139 | error |
| own DLL in a subfolder | 0xC0000135 | warning only, an error since step 3 |
| own DLL missing, but delay-loaded and never used | starts | warning |
| rscleanpc.exe itself | starts | no errors |
| `std::mutex` with runtime 14.34 | 0xC0000005 | error |
| Visual C++ 2008 style, `msvcr90.dll` not shipped | starts | warning, since 0.1.3 |
| reads a DLL that only holds data and lacks its runtime | starts | note, since 0.1.4 |
| its export table points at something else, as after UPX | starts | no errors, since 0.1.6 |
| Visual C++ 2008 style, with its manifest in `app.exe.manifest` | starts | warning, since 0.1.7 |
| the same without any manifest | 0xC0000135 | error |
| own DLL for x86 next to an x64 program, since 0.1.8 | 0xC000007B | error |
| an x86 `version.dll` next to an x64 program, since 0.1.8 | starts | no errors |
| own DLL passes its functions on to a second one, and that one to a third, since 0.3.1 | starts | no errors |
| the same without the third DLL | 0xC0000135 | error |
| the same, and the third lacks one of the functions | 0xC0000139 | error |
| the same, and the third is called `last.part.dll` | 0xC0000135 | error |

None of the 142 trial releases has the subfolder case, so turning it into an error adds no false alarm there.

Results of step 3, 25 December:

- The real Windows check ran again with the new code (2 minutes 6 seconds). All ten programs match, including the subfolder one. The same run used the Action on a Windows runner.
- The zip reader has its own deflate code, so there is still nothing to install. It reads stored and deflated files, since 0.1.6 also Deflate64, zip64, and zips with something in front of them. It checks every checksum and writes nothing to disk. Encrypted files, other compression methods and split zips are reported as not read, with exit code 2.
- 15 Python packages for Windows from PyPI, which are zip files of up to 82 MB, gave the same report when read as a zip and as a folder unpacked by Python. The slowest took 1.3 seconds.
- Five minutes of libFuzzer on two cores (12.1 million runs) with the address and undefined behaviour sanitizers found no crash or hang in the zip reader.
- Installers made with Inno Setup or NSIS, MSI files and nested archives are named as not read. Other kinds of setup programs are not recognised and are checked like any program.
- The Action builds from source, because a downloaded program would have to be trusted separately. The example from the README ran with the published `v0.1.1` and `v0.1.3`: it passed the good zip and stopped at the bad one (job `readme` in `windows.yml`, tried again after every release). That was a workflow of this repository. The repository is public since 31 December, but the Action was not used from another one yet.
- Python packages show many errors for DLLs that Python itself provides. They are not what this tool is for.

Results of the runtime version rule, 25 December:

- Since toolset 14.40 (Visual Studio 2022 17.10) the constructor of `std::mutex` is constexpr and leaves zeros behind. An older `msvcp140.dll` follows a null pointer when it locks one.
- A mutex in that state was locked with Microsoft's own DLLs under Wine. Versions 14.16, 14.26, 14.28, 14.29, 14.32 and 14.34 crashed. Versions 14.38, 14.39, 14.40, 14.42, 14.44 and 14.51 worked. No DLL of version 14.35 to 14.37 was at hand. Microsoft's source for them (tags vs-2022-17.5 to 17.7 of microsoft/STL, `stl/src/mutex.cpp`) still locks through the virtual call that crashes, and 17.8, which is 14.38, no longer does. So the rule covers everything up to 14.37.
- On Windows Server 2022 a program built with Visual C++ and shipped with 14.34 ended with 0xC0000005, and rscleanpc reported an error.
- The rule needs three things in the file: toolset 14.40 or later, an import of `_Mtx_lock`, and no import of `_Mtx_init_in_situ`, which the old kind of mutex uses.
- None of 50 Python packages for Windows gave this error. Eight got the general warning about an older runtime.
- Every other old runtime stays a warning, because no crash is known for it.

Results of the audit, 25 December. Each bug had a failing test before it was fixed:

- Names of imported DLLs and functions could add lines or control characters to the report.
- A file named .exe or .dll that is not a program, or is cut off before its header, was skipped without a word.
- `--allow name` without `.dll` was accepted and had no effect.
- On Windows, a path with characters outside the system's code page could not be opened. Found and checked under Wine.
- An installer for another runtime version or processor turned an error into a warning.
- A plugin that uses functions of its own program was reported as an error.
- A package whose program needs a separate .NET runtime got no note.
- A manifest with a line break before the name of a private assembly was not understood.
- Debug DLLs in the package were reported as if the program could not start.
- Every finding now says which program is affected, which file is the problem, why, and what to do. A test checks this for every kind.

The published 0.1.0 was downloaded and every command in the README was run with it on Linux. Under Wine, the exe checked a folder and a zip file.

Results of the broken packages, 25 December:

- 58 programs with 4 to 19 packaged DLLs each, from four versions of PySide6 Essentials and one of CasADi on PyPI. No GitHub release was downloaded for this. Which DLLs a program needs was taken from llvm-readobj, not from rscleanpc.

| What was broken | Packages | Found by 0.1.1 | Found by 0.1.2 |
|---|---|---|---|
| DLL left out | 491 | 491 | 491 |
| DLL moved to a subfolder | 491 | 491 | 491 |
| DLL swapped for an x86 one | 491 | 491 | 491 |
| DLL replaced by a text file | 491 | 491 | 491 |
| DLL emptied | 491 | 491 | 491 |
| DLL cut in half | 491 | 457 | 491 |
| a used function removed from a DLL | 491 | 491 | 491 |
| one file made to need the debug runtime | 450 | 450 | 450 |

- The 34 misses had intact tables, and nothing compared the size of the file with what its header promises. None of 2,356 real programs and DLLs is reported by the new check.
- The 58 unbroken packages get no error. 13 get the new warning about `qwindows.dll`, because only the imported DLLs were copied into the test packages.
- As a second opinion, 8 of the programs and 120 of the broken packages were started under Wine. All 120 were refused by its loader and all 8 unbroken ones started, the same as rscleanpc says.
- `tests/test_breaking.cpp` does the same with 4,000 random packages on every test run. Four faults were put into the checker to test it. It noticed three, and the fourth after the test files got data behind their tables.
- This measures mistakes the rules were written for. It is not a rate for real releases, which is what the second sample is for.

A Qt program without `qwindows.dll` is a new warning. Under Wine, Qt Linguist without that file showed only the message that no Qt platform plugin could be initialized, and it opened normally with it. Programs that use Qt Gui without opening a window do not need the file, so this is not an error.

## Comparison with the two closest tools

Done on 25 December with tool A in version 1.7.0 (commit cc03880) and tool B in version 0.2.0 (commit 4246dc6), on Linux. The 150 releases of the trial were drawn again from the same Scoop commits with the same seed and downloaded again. The same 142 could be analysed, with the same 2,325 files, and rscleanpc gave the same 30 releases with errors as before.

Tool A got the unpacked folder, and only its findings about DLLs count here. It also looks for passwords, Steam files and other things, which is not compared. Tool B takes single files, so it got every exe of a release, or every DLL if there was no exe. The one release it misses has a program without the ending .exe, which it was not given.

| | rscleanpc | tool A | tool B |
|---|---|---|---|
| **First sample, 30 releases with a program that lacks a DLL** | | | |
| names every missing DLL, as an error | 30 | 2 | 30 |
| names every missing DLL, as an error or as information | 30 | 29 | 30 |
| **First sample, 112 other releases** | | | |
| fails because of a DLL | 0 | 30 | 110 |
| **Second sample, 74 releases with a program that lacks a DLL** | | | |
| names every missing DLL, as an error | 74 | 4 | 73 |
| names every missing DLL, as an error or as information | 74 | 66 | 73 |
| **Second sample, 214 other releases** | | | |
| fails because of a DLL | 0 | 59 | 213 |

The numbers for rscleanpc are from 0.1.3. It was adjusted on both samples, so its zeros in this table are not an independent result. The section on the second sample has that.

What this means, without making it look better than it is:

- Both tools find nearly the same programs. Nobody needs rscleanpc to learn that `vcruntime140.dll` is imported and not in the package.
- Tool B fails almost every release on Linux, because it reports `kernel32.dll` and other parts of Windows as missing there. On Windows it uses the DLLs of the PC it runs on. A small test with a stand-in for that folder showed that a runtime on that PC turns the error into a warning with exit code 0, and developer PCs and GitHub's Windows runners have it.
- If every DLL that Windows has is taken out of the output of tool B, it finds the same releases and has no false alarm. It then also fails 1 and 7 releases for which rscleanpc only warns. So on a Windows PC without the runtime it would do this job about as well. If it learns which DLLs Windows has, this project has little left that is special. With its own shorter list taken out, 21 and 31 of the other releases still fail.
- Tool A calls the missing runtime information on purpose, because Steam can install it. In 38 of 142 and 78 of 288 releases it calls a DLL missing that Windows 10 has, most often `dwrite.dll`, `gdiplus.dll` and `mpr.dll`. Six releases were not understood by its reader, and there it does not mention the missing DLL.
- What only rscleanpc has is the list of what each Windows version contains, an exit code that can be used on any machine, the runtime version rules and reading zip files.

Decision on the 10 January question, taken on 25 December: go on. No rival finds the same problems with as few false alarms today. Both are new and change quickly, so they were looked at again on 31 December, see the next section.

### The two tools on releases that nobody had seen

Written on 31 December, before either tool ran on these releases. Neither has changed since 25 December: the newest commits are still cc03880 and 4246dc6. So the table above still holds. But its two samples were used to adjust rscleanpc, and it could not say which tool is better on others. The 150 releases of the blind round can, see "A blind round for 0.3.13", because none of the three was adjusted on them. The numbers for rscleanpc are the ones from there.

- 36 of them have a program or a DLL that lacks the Visual C++ runtime, as pefile and the second script say. It counts how often a tool names every missing DLL as an error, and how often at least as information.
- In the other releases it counts how often a tool fails because of a DLL.
- Tool A gets the unpacked folder. Tool B gets every program of the release, or every DLL if there is none. Both run on Linux.
- If a tool names the DLLs in all 36 as errors and fails for none of the others, it does the same job, and this project says so and stops.

Results, 31 December. Both tools read all 150 releases.

| | rscleanpc | tool A | tool B |
|---|---|---|---|
| names every missing DLL of the 36 as an error | 36 | 0 | 35 |
| names them as an error or as information | 36 | 36 | 35 |
| fails for one of the other 114 because of a DLL | 0 | 28 | 109 |

- Neither does the same job, so the project goes on.
- Tool A gives the runtime as information, as before. Its errors in the 28 releases are mostly about DLLs that Windows 10 has, such as `uiautomationcore.dll`, `d3dcompiler_47.dll`, `mpr.dll` and `gdiplus.dll`.
- Tool B misses one DLL that only another packaged DLL needs. Most of its 109 are parts of Windows that it does not find on Linux. Without the DLLs that Windows has, 3 of the 109 are left. So the sentence above still holds: on a Windows PC without the runtime it would do this job about as well.
- In 3 of the 114 a DLL lacks the runtime too. For two of them rscleanpc has a warning, because no program needs that DLL to start. The third is the zip with LZMA, which it cannot read and says so (exit code 2). Tool A names it for all three as information, tool B only for the third, as an error.

## Second sample

Rule, written down before any of these releases was downloaded: go through the same shuffled list from place 151, skip a project whose GitHub repository was already met, and take the first 300. Releases that cannot be read are not replaced. The list is made from every manifest in Scoop's Main (commit fd438606) and Extras (commit 4864fd0) whose only 64-bit download is a zip of a GitHub release, in the order of the file names, shuffled by Python's `random` with seed 20261225.

- 288 of the 300 could be analysed, with 8,699 Windows files. Two were over the limit of 500 MB, nine have no Windows binaries, and one is an installer that Scoop only renames to .zip.
- Version 0.1.2, which had never seen them, reported errors in 75 releases. In 72 of them the Visual C++ runtime is missing. For 65 of those, neither the README nor the documents in the package mention it, and for one no README was found.
- Every "missing" was checked with a separate script that uses llvm-readobj and delvewheel's list instead of rscleanpc's own reader and list. It found the same releases. It also found 6 more, and rscleanpc has a warning for each: three ship an installer for the runtime, and in three the DLL lies next to another program of the package.
- Reading a release as a zip and as an unpacked folder gave the same report for all 142 and 288.

Wrong errors in 0.1.2: 2 of 288 releases, or 0.7%. That is below the limit of 1 in 50. With so few cases the true rate could still be up to 2.2% (one-sided 95% limit).

- One program from Visual C++ 2008 names its runtime in the manifest. Winbindex lists `msvcr90.dll` and `msvcr80.dll` in WinSxS as parts of Windows updates for 1709 to 1909, though not in the install images. The clean Windows Server 2022 container has both, as versions 9.0.30729.9635 and 8.0.50727.9680, and a small program that needs `msvcr90.dll` in this way starts there. It is a warning now and not silent, because Windows 10 and 11 were not tried.
- One PyInstaller package has a helper program that is started by the main program. PyInstaller tells Windows to look in its `_internal` folder, and [programs it starts inherit that](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-setdlldirectoryw). Two DLLs in that folder were reported as not found. They get a warning now. The other errors in that release are right.

The sample also showed errors that were right but badly explained. All have a test now:

- When a plugin needed one more runtime DLL than the program, the error said that the program needed both (4 releases in the two samples).
- When a package has programs for x86 and x64, the report could point to the copy of a DLL for the other processor (2 releases).
- A debug DLL that is in the package was listed as missing next to one that really is. This one was found while fixing the first.

After the fixes, 74 of the 288 releases have errors and no wrong error is known. That is not a new measurement, because the fixes were made with these releases in view.

Limits:

- None of these programs was started. An error is called right when the DLL is imported at the start, is not in the package and is not part of Windows.
- Right does not always mean important. In some releases only a helper program is affected, or one that is meant for Cygwin or MSYS2.
- Scoop leans towards command line tools, as in the first sample.

### Its warnings

Checked on 25 December with the 300 releases downloaded again. 0.1.3 gives errors for the same 74 releases, and warnings for 36, 73 in total. A separate script with Python's zipfile and pefile read the imports, processors, versions and toolsets of all 3,567 Windows files in those 36. Every DLL named in a warning is imported, and none of them is in a place where Windows would find it. Four warnings, each in a different release, were wrong all the same:

- Two said that the runtime is too old because its number is lower than that of the toolset. Visual Studio does not renew the runtime with every update, as [Microsoft says](https://devblogs.microsoft.com/cppblog/msvc-toolset-minor-version-number-14-40-in-vs-2022-v17-10/). 17.3, 17.5, 17.7, 17.9, 17.11 and 17.13 bring toolset 14.33 to 14.43 and a runtime one number lower. The pairs are in the history of [conda-forge/vc-feedstock](https://github.com/conda-forge/vc-feedstock). In a third release the warning is right but listed 22 files too many.
- Two said that a DLL will not work, and it only holds icons or texts. It exports nothing and imports only what the compiler's startup code calls. Such data can be read without the missing runtime. It is a note now. On Windows Server 2022 a small program could open a DLL of this kind as data and could not load it in the normal way. The first try of that also showed that the list of startup functions lacked two names that x64 DLLs have.

Others were right but gave a wrong reason or bad advice:

- An x64 plugin was said to get the x86 runtime that lies next to an x86 program. It would never look there. The reason now is that the runtime is missing for x64.
- For `vulkan-1.dll`, `packet.dll` and some others the advice was to ship them. They come with a graphics driver, Npcap and so on. The report now names what installs them. It knows the Vulkan loader, CUDA, HIP, Java, Npcap, Python and the DirectX runtime of June 2010.
- Up to three warnings described one problem, when several DLLs are in the same folder where the program does not look. That is one warning now.

After the changes the second sample has 63 warnings in 33 releases, and the errors are the same in both samples. The 14 releases of the first sample that have warnings were read too, without finding anything new. One of its releases is no longer on GitHub.

One warning that looked wrong was right. A Python program lacked `python3t.dll`, which Python 3.15 loads for some modules, so one of its modules cannot be loaded.

## Third sample

Rule, written down on 25 December before any of these releases was downloaded, for version 0.1.5:

- The first two samples come from Scoop. This one comes from winget, whose list is kept by other people: [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs) at commit 76cffec6, 17,663 packages. For each package only the highest version counts.
- The package names are sorted and then shuffled by Python's `random` with seed 20261226. Going through that list, a package is taken if its manifest has an x64 download that is a zip of a GitHub release with programs that run from the unpacked folder (`InstallerType: zip`, `NestedInstallerType: portable`). If there are several such downloads, the first one is taken.
- A project is skipped if its GitHub repository appears anywhere in Scoop's Main or Extras at the commits named above, so nothing from the first two samples can come back. It is also skipped if it was already met in this list.
- The first 300 are the sample. Releases that are over 500 MB, cannot be downloaded or cannot be read are counted and not replaced.
- An error is wrong if the DLL is not imported at the start, or is in the package where Windows finds it, or is part of Windows. A warning is wrong if what it says is not true of the files. Each one is checked with a separate script that uses pefile and delvewheel's list. The script also looks for missing DLLs that rscleanpc did not report.
- The limit is the same as before: more than 1 in 50 releases with a wrong error is too many.

Results, also on 25 December. The 300th package was at place 2,773 of the list.

- 290 of the 300 could be analysed by 0.1.5, with 4,460 Windows files. Six downloads no longer exist, two are over the limit of 500 MB, and two zips use Deflate64, which 0.1.5 could not read.
- 50 releases have an error, and none of the 50 is wrong. With 0 of 290 the true rate could still be up to 1.0% (one-sided 95% limit).
- 49 of them lack the Visual C++ runtime, and one lacks a MinGW DLL. For 46 of the 49, neither the README nor the documents in the package mention the runtime. Text that only appears in a list of licenses was not counted as a mention.
- The winget entry of 24 of the 49 names the runtime as something to install first. Those entries are written by other people, so they had found the same problem. Nine more analysed releases have such an entry and get no error. Four of them get a warning about the runtime. The other five do not import it.
- 22 releases have warnings, 27 in total. All of them are true: the imports, versions and .NET settings were read again with Python.
- The second script found nothing that rscleanpc had missed. Delvewheel's list starts at Windows 7, so names that Windows got later were left out by hand. After that the script named missing DLLs in three releases without an error. One has a warning, because the installer for the runtime is in the package. In two the DLL is in a folder that the program's manifest names.

What was wrong is that four sound releases ended with "could not be read", and that can stop a build with exit code 2. Each cause had a failing test before it was fixed in 0.1.6:

- Deflate64, in two releases. The zip reader knows it now. The test data was unpacked by the inflate64 package for Python with the same result, and the checksums of the real files match.
- An exe packed with UPX. Its export table points into packed data. Only files that import from the exe need that table, so it is no longer a reason to stop.
- A driver whose sections begin at offsets that are not multiples of 512. The reader rounded them down, which Windows does not do for such files.

### Trying the changes on more releases

To see that nothing else changed, 0.1.5 and 0.1.6 were run on the 292 releases and on 447 from Scoop. Those were drawn like the first two samples, but the list came out with 1,653 entries instead of 1,650, so the order is another one and an unknown part of them is new. This was not planned as a measurement.

- The same three causes turned up there, once each.
- One release got more than a hundred wrong errors from 0.1.5. Its program was made with Godot, which had put its data into a section that claims 8 bytes of memory and has 34 MB in the file. The reader took the whole 34 MB for the addresses of that section, and so it read game data where the import table was expected. Windows maps only as many pages as the section claims. A test showed it first, and 0.1.6 reads the program correctly.
- 91 of the 447 have an error in 0.1.6. The second script finds every DLL named in them missing as well.

This matters more than its number suggests, because Godot games are the kind of release this tool is for, and there are hardly any in the lists of Scoop and winget.

After the changes, five minutes of libFuzzer on the zip reader (4.4 million runs) and on the program reader (0.9 million runs) found no crash or hang. All fourteen programs in the Windows container gave the expected result, see the table under "Order of work".

Found by reading the code, also with a failing test first: a package with a DLL, a driver and no exe was not treated as a library, because the driver counted as a program. Its missing DLLs were warnings and not errors.

A program whose manifest is a separate file (`app.exe.manifest`) was not covered by 0.1.6. One release of the third sample has such a file, and it makes no difference there. None of the fourth sample has one. 0.1.7 reads them when the exe has no manifest of its own, because a program from Visual C++ 2005 or 2008 would otherwise get a wrong error.

## Fourth sample, only games

Rule, written down on 25 December before any of these releases was opened or checked, for version 0.1.6:

- The list comes from [GH Archive](https://www.gharchive.org), which records public events on GitHub: every repository that published a release with a zip file between 1 July and 24 December 2026. Only its newest release in that time counts. Out of its zip files, those with "win" in the name come first, then those that name no other system. Files for arm, servers and debugging are left out. If several are left, one with "64" in the name is taken, and then the first by name.
- Zips under 10 MB or over 500 MB are left out. So are repositories that appear in Scoop's Main or Extras at the commits named above or in the third sample.
- The repositories are sorted by name and shuffled by Python's `random` with seed 20261227. Going through that list, only the list of file names inside each zip is read, to see what the program was made with:
  - Unity: `UnityPlayer.dll`
  - Unreal: a program ending in `-Shipping.exe`, or an `Engine/Binaries` folder
  - Godot: a `.pck` file, or an exe with a section named `pck`
  - small engines: LÖVE (`love.dll`), GameMaker (`data.win`), Ren'Py, RPG Maker, MonoGame or FNA, pygame, raylib, SFML and Allegro, each by the name of its library
- The first 100 Unity, 100 Godot, 50 Unreal and 100 small-engine releases are the sample, or as many as there are when the list ends. A zip that cannot be downloaded or read is counted and not replaced.
- What counts as a wrong error or a wrong warning, the second script and the limit of 1 in 50 are the same as for the third sample. "Could not be read" for a sound file is counted as well.
- An engine's files say that a program was made with that engine, not that it is a game. Some will be tools or mods.

Results, 26 December. The list had 44,224 releases. For 9,078 of them the file names could not be read, mostly because the release no longer exists. That left 100 Unity, 100 Godot, 100 small-engine and 25 Unreal releases, which is every Unreal one in the list. All 325 could be downloaded and read, with 29,901 Windows files.

| Result of 0.1.6 | Unity | Godot | Unreal | Small engines | All |
|---|---|---|---|---|---|
| releases | 100 | 100 | 25 | 100 | 325 |
| with an error | 0 | 1 | 5 | 9 | 15 |
| with a wrong error | 0 | 0 | 0 | 0 | 0 |
| with a warning and no error | 18 | 12 | 20 | 38 | 88 |
| with a wrong warning | 0 | 0 | 19 | 0 | 19 |
| with a file that could not be read | 0 | 0 | 0 | 0 | 0 |

- All 15 errors are about the Visual C++ runtime, and the second script finds the same DLLs missing. Four of the 15 are copies of one program in different repositories. With 0 wrong of 325 the true rate could still be up to 0.9% (one-sided 95% limit).
- 96 releases have warnings, 129 in total, counting those that also have an error. A script with pefile read the imports, versions and .NET settings again for each of them.
- Most warnings for Unity and Godot games are about plugins. Their DLLs need the runtime and the game does not, so the game should start and the plugin should fail.

The wrong warnings: an Unreal package has `vc_redist.x64.exe` in `Engine/Extras/Redist/en-us`, and 0.1.6 said that nothing shows that users run it. That is not true. The small exe at the top contains that path and the question "Would you like to install them now?", and [a reply in Epic's forum](https://forums.unrealengine.com/t/required-dependencies-for-ue4-games/4826?page=2) describes it. In the 20th package the installer is in another folder, where that exe does not look, so its warning is right.

Changed in 0.1.7, each with a failing test first:

- When a program contains the path or the name of the installer, there is a note instead of a warning. It is a note because the program was not run. The first version of this also believed the installer itself, which contains its own name. Comparing the reports for all 325 releases showed that.
- `UEPrereqSetup_x64.exe` and `UE4PrereqSetup_x64.exe`, the installers of older Unreal versions, are recognised. None was in the sample. Before, such a package got an error.
- When a plugin needs one more runtime DLL than the program, the warning about an installer said that the program needs both.

After that, 0.1.7 gives the same 15 errors and 110 warnings in 77 releases. Five minutes of libFuzzer on the zip reader, which now also looks for these names and manifests, found no crash or hang (7.2 million runs).

Limits: only projects on GitHub, and only zips up to 500 MB, so large games are missing. None of the programs was started.

## Fifth sample, zips over 500 MB

Rule, written down on 26 December before any of these releases was opened, for version 0.1.7 and the code after it:

- The first four samples leave out every zip over 500 MB. This one has nothing else. GitHub does not take files over 2 GB.
- The list comes from GH Archive again, this time from 1 to 24 December 2026. The newest release of each repository and one of its zip files are chosen as for the fourth sample, and repositories in Scoop's Main or Extras are left out.
- The repositories are sorted by name and shuffled by Python's `random` with seed 20261228. They are downloaded one after the other, checked and deleted. A zip without a Windows program or DLL is counted and skipped. The sample ends at 40 releases with Windows programs, or at the end of the list.
- Wrong errors, wrong warnings and files that could not be read are counted as before. Time and memory are measured too.

Results, 26 December. The list had 305 releases, 281 GB in total. The 40th release with Windows programs was at place 75. 12 of the 75 downloads no longer existed or failed, and 23 had no Windows program. The 40 zips have 4,942 Windows files.

- 11 releases have an error in 0.1.7. The second script finds the same DLLs missing, and every DLL, version and toolset named in the reports was compared with what pefile reads. No error is wrong by the rule. With 0 of 40 the true rate could still be up to 7%, so this sample says little about the rate.
- 8 releases have warnings, all of them true. No file could not be read. In three releases there was nothing to check: two have only .NET DLLs and one has boot programs.
- Half of the zips took less than 3 seconds, the slowest 14. The memory is that of the zip plus its largest program: 2.25 GB for a zip of 2.15 GB.

Two of the errors are right and still of no use:

- A web version of a game from the 1990s has the files of the old CD in its data folder, and some of them are programs named `370.bin` and the like. Nobody starts those. Problems of such files are warnings since 0.1.8. In 199 releases from Scoop, taken at random, no error is about a program with such a name.
- Three releases bring a Python with setuptools, which has templates for launchers. Four of these are x86 programs that need `vcruntime140.dll`, and in two of the three there is no other error. The only way to a passing build was to allow `vcruntime140.dll`, which hides the same problem in the main program. That is why 0.1.8 has `--skip` with the path of a file. The report says how many files each path matched, so a path that matches nothing is noticed.

After the changes, 10 of the 40 releases have an error, and the only one that changed is the one with the old CD. Limits: none of the programs was started, and most of these releases are one large program with few DLLs.

## Second audit

26 December, all source files, the workflows, the README and this plan. Each bug had a failing test before it was fixed in 0.1.8:

- `msvcm80.dll` and `msvcm90.dll`, which C++ programs with .NET code from 2005 and 2008 need, were not known as parts of the Visual C++ runtime. Such a program got an error although its manifest names the runtime. Windows Server 2022 has both in WinSxS, next to the DLLs that were known.
- Two API sets, `api-ms-onecoreuap-print-render` and `api-ms-onecoreuap-settingsync-status`, were in the list but reported as missing DLLs, because their names begin differently.
- `vc_redist.x64.exe` in a package without other programs counted as its program. Missing DLLs of a plugin or library were then warnings and not errors. For the same reason a DLL next to the installer was only a warning.
- Archives like `.tar.gz` in the package were not named as not read.
- A file name with the character U+009B could send a command to some terminals.
- The Action did not find a zip with square brackets in its name, such as `Game [x64].zip`, and stopped with "there is no file or folder at the given path".

One suspicion was wrong. rscleanpc says nothing about an x86 DLL next to an x64 program when Windows has a DLL of that name, and I expected such a program not to start. In the container it starts, because Windows passes over the wrong file and takes its own. The row is in the table under "Order of work".

What the README said and the code did not do: a program that names the installer does not have to lie next to it, and not every installer is listed as not checked. Both sentences are corrected. Everything else in it was compared with the code or tried: the downloads and their checksums, both commands to build it, each command and option, and each input of the Action, run from its script on Linux.

0.1.7 and the new code were compared on 199 releases from Scoop. The errors and warnings are the same. Four reports differ in what they say about archives or in the number of files, as intended. After the changes, libFuzzer ran for 200 seconds on each reader without a corpus (4.8 million and 78.7 million runs) and found no crash or hang.

### More of them

Rule, written down on 26 December before any of these was downloaded, for version 0.1.8: the same list goes on at place 76, until 60 more releases with Windows programs are checked or the list ends. Everything else stays as above. If none of the 60 gets a wrong error, the upper limit for all 100 is 3.0%, and 4.9% for the 60 alone.

Results, 26 December:

- The 60 have 16,021 Windows files. The last one was at place 180 of the list.
- 13 have an error and 24 a warning. All of them were compared with what pefile reads: 96 statements about DLLs, versions and toolsets, and none was wrong. Every file could be read. The slowest zip took 48 seconds, and the most memory was 3.4 GB.
- So no release out of 100 has a wrong error, and the true rate can be up to 3.0% (one-sided 95% limit). For the 60 alone it is 4.9%. Disk space was no limit, because each zip was deleted before the next one. To get below 2% it would take 150 releases, and the list has about 70 left.

## Files taken out of clean packages

The samples above show how often an error is wrong. This one is about problems that are not reported. "Results of the broken packages" did that with 58 programs from PyPI, and only with DLLs that a program imports.

Rule, written down on 26 December before any of these releases was downloaded, for version 0.1.8:

- The list comes from GH Archive, 1 to 24 December 2026, with the newest release of each repository and one of its zip files, chosen as for the fourth sample. Only zips from 1 MB to 500 MB count. Repositories in Scoop's Main or Extras are left out. The list is sorted by name and shuffled by Python's `random` with seed 20261230. A few of these releases may also have been in the fourth sample.
- A release is taken if 0.1.8 with `--allow dotnet` finds no error, no warning and no unreadable file, and if there is something to take out. The first 100 such releases are the sample.
- What can be taken out is decided by a separate script with pefile and dnfile, never by rscleanpc. One file is taken out at a time, and then the package is checked again. If a package has more than 10 files of one kind, 10 are picked at random.

| Kind | Which files | Caught means |
|---|---|---|
| A | a DLL next to a program that Windows loads at its start, directly or through other DLLs, and that Windows does not have | an error that names the file |
| B | the same, but part of the Visual C++ runtime | an error that names the file |
| C | a DLL that only another DLL of the package imports, if there is no second copy | an error or a warning that names it |
| D | a file without which .NET does not start the program: its own DLL, `hostfxr.dll`, `hostpolicy.dll`, `coreclr.dll` and `System.Private.CoreLib.dll` if the package brings them, and `.runtimeconfig.json` if it does not | an error or a warning that names it |
| E | another .NET DLL that a .NET program, or a DLL it refers to, names as a reference | an error or a warning that names it |

The first version of this table counted everything in `.deps.json` for D. Before any release was downloaded, that was tried with a small .NET 8 program on Linux: with one listed file missing at a time, the program with its own runtime still started without 163 of its 174 listed .NET DLLs. So only the files without which it cannot start are in D, and a referenced DLL, which matters when the program first uses it, is in E.

- Good enough is 99% of A and of B, and 95% of C. Each miss is read, whatever the share is.
- D and E were never looked at before, and the README only says that native DLLs of .NET files are not seen. If less than 90% of D is caught, a rule for it is tried. For E the number decides between a rule and a sentence in the README.
- A new rule must not give a wrong error or warning on the unbroken releases of this sample, on the 40 large ones and on the 199 from Scoop.

Results, 26 December. The 100th release was at place 766 of the list. The references of .NET files were read with Microsoft's System.Reflection.Metadata and not with dnfile, which needed too much memory. For one release both gave the same result.

| Kind | Packages | Files taken out | Caught by 0.1.8 | Caught by 0.1.9 |
|---|---|---|---|---|
| A, own DLL needed at start | 34 | 126 | 126 | same rule |
| B, Visual C++ runtime | 14 | 33 | 33 | same rule |
| C, DLL needed by another DLL | 50 | 253 | 253 | same rule |
| D, .NET cannot start without it | 27 | 125 | 0 | 125 |
| E, referenced .NET DLL | 32 | 274 | 0 | 232 |

- A, B and C are good enough by the rule. Files of one package are alike, so the number of packages says more: with no miss in 34, 14 and 50 of them, up to 8%, 19% and 6% of such packages could still have one.
- Nothing at all was said when a .NET program lacked its own DLL or a part of .NET. That is the finding of this sample.
- One release has two programs that each bring .NET. The first version of the new rule found 2 of its 10 files of D, because it took the files of one program for those of the other. A test showed that too, and the numbers above are from after the fix.
- One file of E that is not caught is only in "and 10 more" at the end of a long warning. The other 41 belong to seven programs for .NET Framework. They have no list of their DLLs. A rule would have to know every DLL of .NET Framework and every way to pack DLLs into a program, so the README says that these are not seen.
- Packages with a missing file that is loaded by name are not in this sample, because nothing in the files tells which ones those are.

The rule in 0.1.9 looks at an exe that has the name of its DLL and of `hostfxr.dll` inside, as `dotnet publish` makes it. In windows.yml a program with its own .NET was started without `app.dll`, `hostfxr.dll`, `hostpolicy.dll`, `coreclr.dll`, `clrjit.dll` and `System.Private.CoreLib.dll`, one at a time. None of the six started. Without a DLL that it only needs later, it started. That is why the files from `.deps.json` are a warning.

What the rule says about packages that nobody changed:

- 45 releases of this sample have a published .NET program, not only the clean ones. Three get something new. Two have the exe and its DLL but nothing of the .NET that `.deps.json` lists. They get an error, and it is right for the zip alone. They look like updates for a program that is already installed. The third lacks DLLs that the `.deps.json` of two of its programs list. That is true, but of the 16 that were looked up only 2 are still referenced, so the programs probably work without most of them.
- 14 of the 100 large zips have such a program, and nothing changed there.
- Of the 199 releases from Scoop, one got a wrong warning. Costura had packed the DLLs into the program, and `.deps.json` still lists them. A test showed it first, and 0.1.9 recognises Costura. Other tools that merge DLLs can still cause this warning, and `--allow` turns it off.

After the changes, libFuzzer ran for 100 seconds each on the new code for .NET files (148 thousand runs) and on the zip reader (1.9 million runs) and found no crash or hang.

## DLLs of programs for .NET Framework

The sample above left one gap: 41 of the 42 files that 0.1.9 does not notice belong to programs for .NET Framework. Those programs have no `.deps.json`, but each file has a table of the .NET DLLs that it refers to (AssemblyRef).

Rule, written down on 26 December before it was tried on any release:

- For every exe built for .NET Framework the names in that table are looked up. When a DLL is neither in the package nor part of .NET Framework, that is a warning. It is not an error, because the program starts and stops only when it first needs the DLL. A compiler leaves out references that the code does not use, so a name in the table of the program itself means that some part of it needs the DLL.
- The list of what belongs to .NET Framework comes from Microsoft's reference assemblies on nuget.org (`Microsoft.NETFramework.ReferenceAssemblies`), plus what else a new Windows has in its global assembly cache.
- [Windows looks](https://learn.microsoft.com/dotnet/framework/deployment/how-the-runtime-locates-assemblies) in the folder of the program, in a subfolder with the name of the DLL and in the folders that its `.exe.config` names. A DLL that is anywhere in the package gets no warning at first, because a wrong folder is a different question.
- Nothing is said about a program that brings the DLL in another way. To do that, a program has to handle the event `AssemblyResolve`, whether Costura or its own code does it, and that name is then in the file. Tools that merge DLLs into the program take the names out of the table.
- Two versions are measured: only the table of the program, and also the tables of the DLLs that it refers to.
- It is measured on the same 100 clean releases, with the same choice of files, and then on every release up to place 766 of that list that has a program for .NET Framework, without taking anything out. Each warning there is read. After that the rule is fixed and tried on the next releases of the list, from place 767 on, until 100 more with a program for .NET Framework are found.
- The rule is added if it finds at least 90% of the files taken out of such programs and no more than 1 in 50 of the unchanged releases gets a wrong warning. A warning is wrong if the program has the DLL after all, packed into a file or in another place where it looks, or if Windows has it. If the program refers to the DLL and nobody ships it, the warning is right, but it counts separately when the program seems to work without it.

First results, 26 December, and the rule as it was fixed before the next releases were looked at:

- The list was drawn again from the same data with the same seed, and the releases were downloaded again.
- 24 releases up to place 766 have a program for .NET Framework, and so do 28 of 450 from Scoop, which were added because 24 are few.
- The tables of the DLLs are too noisy. Three of the 28 from Scoop would get a warning for a part of a library that the program does not use. Only the table of the program counts.
- The reference assemblies are not enough. Two programs refer to `System.Runtime.WindowsRuntime`, which Windows has and the reference assemblies do not. The names in the global assembly cache of a Windows 10 20H2 container image from Microsoft were added. It has everything that the reference assemblies have, except two native helper files.
- Two programs handle `AssemblyResolve` and still ship their DLLs as files, so that event alone says too little. The rule is silent only if the program also has something that looks like a packed DLL: a second program image in the file, or a resource whose name says Costura, `.dll`, `.exe`, `.zip`, `.gz` and the like.
- With this, one of the 52 releases gets a warning. It is right: the program refers to a PDF library that the package does not have.

Results on releases that were not looked at before, 26 December. The 100th with a program for .NET Framework was at place 3,624.

- 4 of the 100 get a warning, and one of them is wrong. A package for .NET 8 has a library that somebody built as a program. It is named `.dll`, and Windows cannot start it. Now only files that end in `.exe`, `.com` or `.scr` count, and only if they refer to `mscorlib`, which newer versions of .NET do not have. With 1 of 100 the true rate could be up to 4.7% (one-sided 95% limit).
- The other three are right: the DLL is not in the package and not part of Windows. One is a speech library that Microsoft offers as a separate download. One program refers to the interface of another program that is not there. The third package is an update for a program that is already installed.
- After the change, 4 of all 152 releases have such a warning, and none of the four is wrong.

Files taken out of the 100 clean releases again. Five of them have a program for .NET Framework that uses DLLs of its own, 68 files in total.

| Which DLL | Files | 0.1.9 | 0.1.10 |
|---|---|---|---|
| the program refers to it | 28 | 0 | 28 with a warning |
| only another DLL refers to it | 38 | 0 | 38 with a note |
| only another DLL refers to it, and .NET Framework has its own | 2 | 0 | 0, and nothing is missing |

So the rule finds all of the first kind and not the 90% of both that I had asked for. A warning for the second kind would have been useless in most cases: 7 of the 152 releases would get one, for things like a .NET Core class that a library only uses there. It is a line under "not checked" instead, which does not stop a build.

In windows.yml a small program without its DLL ended with 0xE0434352 when it needs the DLL at once, and started when it needs it later. So nothing in the file tells the two apart, and it stays a warning.

Not covered: a DLL that lies in the folder of another program of the package counts as there. One release has 12 DLLs in such a folder, and its files do not show how the program finds them. `--windows` with a version before 1803 has an older .NET Framework, and the list is that of 4.8.

The names from the Windows 10 image were compared with those in Microsoft's image of Windows Server 2025. All of them are there too, except the same two helper files. The table was read by a second program in Python for 161 programs, with the same names each time.

### What .deps.json lists and nothing uses

The rule from 0.1.9 gave a warning or an error for three releases of the sample above that nobody had changed. Two are updates and the error is right. The third was published with its unused files deleted, and `.deps.json` still lists them. The two warnings for it named 22 and 6 DLLs.

Since every .NET file says which DLLs it uses, 0.1.10 compares. Three of the 22 are used by a file in the package and stay in one warning, and the second warning is gone. The rest are a line under "not checked". Files like `netstandard.dll` do not count for this, because they name every DLL that they forward to and use none.

A small .NET 8 program with two NuGet packages and a library of its own was tried on Linux to see whether a warning is enough. It started without each of their files, both with its own .NET and with an installed one.

Up to ten referenced DLLs were taken out of each of 20 releases for newer versions of .NET, one at a time, 183 in all. Each one was noticed, 179 in a warning and 4 in a note.

## Third audit

26 December, all source files, the README and this plan, for 0.1.10.

- Two of 3,693 downloaded zips have names in an old code page. The report repeated the bytes as they were, which is not valid text. Such bytes are now shown as `?`, and `--skip` takes the name as the report shows it. A test failed first.
- The README said that a zip of 2 GB needs a little more than 2 GB of memory. It needs as much as the zip and its largest program together, and the most in the measurements was 3.4 GB.
- The example report, the numbers in the README and the sentences about options and exit codes were compared with the program and this plan. Nothing else was wrong.

libFuzzer ran for 150 seconds on the program reader, starting from 150 real .NET files (1.1 million runs), and for 60 seconds on the zip reader (2.1 million runs). It found no crash or hang.

## Releases without .NET, 0.1.9 against 0.1.10

Rule, written down on 26 December before any of these releases was downloaded:

- Nearly everything that changed in 0.1.10 is about .NET, and the measurements for it were too. This one is only about releases without .NET, where the two versions should say the same.
- The list is made from every manifest in Scoop's Main (commit fd438606) and Extras (commit 4864fd0) whose only 64-bit download is a zip of a GitHub release, as for the second sample, and shuffled by Python's `random` with seed 20261231. A repository counts once. Some of these releases were in earlier samples, which does not matter for a comparison.
- A release is taken if it has a Windows program or DLL and a separate script with pefile finds no .NET in it: no file with a .NET header, no `.deps.json` or `.runtimeconfig.json`, and no exe with the mark of a .NET program in a single file. The first 200 are the sample. Zips over 500 MB and downloads that fail are counted and not replaced.
- The whole reports and the exit codes are compared, not only errors and warnings. Every difference is read and explained from the files. If it is a mistake in 0.1.10, a test shows it before it is fixed.
- As a second check, the same script looks up every DLL that an error calls missing: a program must import it, it must not lie next to that program, and it must not be in delvewheel's list.

Results, 26 December. The list has 1,653 entries. The 200th release without .NET was at place 237. Before it, 28 releases have .NET, 7 have no Windows files and 2 could not be downloaded.

- All 200 reports are the same to the last character, and so are the exit codes. The releases have 3,456 Windows files.
- 52 of the 200 have an error, 50 of them because of the Visual C++ runtime. The second script finds every DLL missing that an error calls missing. One other error is about a DLL in another folder, and it is right too.
- In one release, three programs lack different parts of the runtime, and the error names all parts for all three. That is more than the first program needs. The advice is still right, so it stays.
- The script also named DLLs that rscleanpc does not. They are parts of Windows 10 that delvewheel's list for older versions does not have, such as `d3d12.dll` and `shcore.dll`, files that only drivers use, and one DLL in a folder that the program's manifest names.

So nothing had to be fixed here. With 0 of 200 the share of such releases that 0.1.10 reports differently could still be up to 1.5% (one-sided 95% limit).

## Hostile files

26 December. The code that reads files was run on inputs made to break it, with the address and undefined behaviour sanitizers.

- `tests/fuzz_package.cpp` makes whole packages at random: programs and DLLs for four processors, .NET files, settings, manifests and installers, some of them damaged or cut, in a zip that may be damaged as well. Each one goes through the check and both kinds of report. 300,000 packages gave no crash, no contradiction between exit code and report, and no character that a terminal could take for a command. 4,000 of them run with every test.
- libFuzzer ran for four minutes on the program reader (9.7 million runs) and on the zip reader (1.0 million runs), which now includes the check and the reports. It found nothing, and neither did two more minutes with the final code.
- 21 files were made by hand to be large or nested: a million imports or exports, 60,000 sections, names of 60,000 characters, JSON nested three million deep, 30,000 programs, a chain of 8,000 DLLs, zips in zips, and thousands of zip entries for the same data. None crashed, but five did not finish within a minute.

The five had four causes. `tests/test_hostile.cpp` ran into its time limit before they were fixed, and takes a fifth of a second now:

- Every address was looked up in all sections. They are searched by halves now, which needs them to be in order. A file with more than 1,000 that are not in order is reported as not read.
- A program that names the runtime installer in 400,000 different folders was compared with itself again and again. 1,000 names are enough.
- `<supportedRuntime` in a `.exe.config`, or `<dependentAssembly` in a manifest, a million times without an end.
- Zip entries that share their data. Such a zip is refused, as Info-ZIP's unzip does.

One more was found on the way: a program over 2 GB in a folder was read into memory as a whole, while the same file in a zip was named as too large. Both do the latter now.

4,000 programs that all load the same 400 DLLs were said to take 8 seconds, because each program is followed on its own. Measured again on 26 December, the time depends on how the DLLs are connected. When every program loads all 400 itself, it is 2 seconds. When each DLL loads the next one, it was 39. The way from the program to a DLL was written out for every DLL that was loaded, and is only needed for the few that are reported. Now it is written out only for those, and both cases take less than 2 seconds. 200 programs with a chain of 4,000 DLLs are in `tests/test_hostile.cpp`. That did not finish in a minute before and takes less than a second now. The reports of both versions are the same to the last character for 96,446 random packages from `tests/fuzz_package.cpp`.

libFuzzer ran again on 26 December with the code of 0.3.7, five minutes for each reader: 4.9 million runs on the program reader and 2.1 million on the zip reader. Nothing crashed, hung or read outside a file. With the code of 0.3.8 it was 4.6 and 1.8 million runs, with the same result.

Tried again on 26 December with the code of 0.3.1:

- 150,000 random packages from `tests/fuzz_package.cpp` and 60,000 more with the sanitizers, 0.7 million runs of libFuzzer on the zip reader with the check and the reports behind it, and 2.0 million on the program reader. Nothing crashed. One package had a name in its `.deps.json` with a character that no terminal should get. JSON can write any character as `\u001b`, and only the names in programs and zip files were cleaned. A name could also start a line of its own in the report. Both are fixed, and a test failed first.
- Packages made by hand: names of 100,000 characters, thousands of files with the same name, DLLs that load each other in a circle, and functions that are passed on without an end. The slow ones were packages without a program, where each DLL is followed on its own. 200 DLLs that all load each other took 3 seconds, and the time grows with the third power of the number. The check stops after 200 million steps now, about half a minute, and names the DLL that it had reached under "could not be read". None of the 930 releases of the last sample got that far.

## What a newcomer runs into

26 December. The README, `--help` and the description of the Action were compared with the code, and the mistakes that somebody makes on the first day were tried. Fixed in 0.1.11:

- `rscleanpc app.exe` said only that this is not a complete zip file. It says now that a program can only be checked together with its folder.
- A typing mistake in `--allow` was not mentioned anywhere, and neither was a comma between the names in the Action. The report lists names that had no effect now, as it did for `--skip`. A test failed first. The list of allowed names also left out three cases where a name did have an effect: `qwindows.dll`, `dotnet` for a program without an exe, and a DLL that only a file with icons needs.
- `fail-on-warnings: yes` in the Action was taken for `false` without a word. Anything but `true` and `false` stops with a message now.
- `--help` and the README did not say that a wrong command also ends with exit code 2.
- The README had four paragraphs of measurements before the first instruction. They have a section of their own now, behind the instructions. What was never tried is still at the top.
- The README did not say that the programs are not signed, that `--fail-on-warnings` exists outside the Action, and what to do about a wrong error.
- It called `qwindows.dll` the only DLL that is known although it is loaded by name. Since 0.1.9 the files of .NET programs are known too.

## Plugins without their program

A package without an exe is a library, and an error for each DLL that it lacks was the rule since the first version. A plugin with 15 DLLs of its program got 15 errors, 62 lines in all. They are one error of three lines now when everything that the report says about them is the same: the programs, the files that need them, the way to them and the advice. The names after the tenth are only in the advice, for `--allow`. A test failed first. In 96,441 random packages both versions name the same DLLs for the same files.

The bigger question is whether these are errors at all. When the program that loads the plugin brings the DLL, the plugin works. No earlier sample was made of plugins, and one that I looked at counted such an error as right.

Rule, written down on 26 December and put into this repository before any of these releases was downloaded:

- The list comes from GH Archive, all 720 hours of June 2026, which no earlier sample used. Only the newest release of each repository in that month counts. From it one zip of 5 KB to 300 MB is taken whose name mentions no other system, no source and no symbols, the first with "win", "x64", "x86" or "amd64" in the name if there is one.
- The name of the repository or of the zip has a word such as plugin, vst, obs, addon, mod, loader, hook, lib, sdk, dll or driver. Of several zips with the same name except for numbers only the first counts. The list is sorted by repository and shuffled by Python's `random` with seed 20270105.
- That gives 721 addresses. The archive has no releases at all in 188 of the 720 hours, nearly all from 18 to 25 June. The list stays out of the repository, because it names other people's projects. The SHA-256 of the list, one address in each line, is `1c156a19b2456a6666e7612ec82127ec99923df85eed79cebf4bb661444e9195`.
- The first 100 releases with a DLL that is not only .NET and without any program are the sample. pefile decides that, not rscleanpc. If the list ends before, it is what there is.
- Each DLL that an error calls missing is put into one of three groups. *Host*: the program that loads the plugin brings it. *Own*: the author of the release has to ship it or name it. *Runtime*: the Visual C++ runtime, which the program may or may not bring. What the program is comes from the README of the release or from the name of the DLL. If neither settles it, the DLL counts as *own*.
- An error about a DLL of the host is counted as a wrong error here, because the plugin loads.
- If more releases have an error only because of the host than have one of their own, a missing DLL other than the runtime becomes a warning in a package without a program. Otherwise the errors stay, and the README says what to do about DLLs of the host.

Results, 26 December. The list ended before there were 100. 43 of its 721 zips have such a DLL and no program, 104 have a program, 396 have neither, and 178 could not be opened, 175 of them because the address no longer has a zip.

| 43 releases | |
|---|---|
| with an error | 30 |
| about the Visual C++ runtime | 25 |
| about another missing DLL | 13 |
| of these, all of them from the host | 11 |
| of these, one of their own | 2 |

- The hosts are OBS Studio, X-Plane, Python, Blender, GTA V with Script Hook V, Counter-Strike 2 and a server for Minecraft. For 5 of the 11 the host was the only reason for an error, so a build of the author would have stopped for nothing. By the rule above a DLL that is missing in a package without a program is a warning now.
- The 2 of their own are a library that needs CUDA and one that was packed without two of its DLLs. They are warnings now as well. That is the price.
- A missing runtime stays an error, for MinGW too. Whether the host brings it cannot be seen in the package. OBS Studio needs the same runtime itself, so for its plugins the error is probably wrong as well. The report now says that `--allow` is for this case.
- The second script, with pefile and delvewheel's list, names the same missing DLLs in all 43. The only others are `dxcore.dll`, which Windows 10 has since 1903, and `node.exe`, which the report calls the program that loads the plugin.
- The errors in the 43 reports went from 61 to 42 by naming DLLs together, and the lines from 391 to 314.

Rule for a second round with the new code, written down on 26 December and put into this repository before any of these releases was downloaded:

- The list is made in the same way from July to September 2026, with seed 20270106 and without the repositories of the first list. It has 3911 addresses, and its SHA-256 is `237755500aee776c3ab7f47b4cbf651cc5ddecf97f169f5fdc07579d3469fd06`.
- The first 60 releases with such a DLL and without a program are the sample, or fewer if the list ends.
- An error is wrong if it is about a DLL of the host or if what it says is not true of the files. A warning is wrong only if what it says is not true. A missing runtime is counted on its own.
- More than 1 in 50 releases with a wrong error is too many.

Results, 26 December. The 60th was at place 913 of the list.

- 29 releases have an error and 31 have none. Every error is about a runtime: 28 times that of Visual C++ and once that of MinGW. No statement in the reports is wrong. With 0 of 60 the true rate could still be up to 4.9%.
- 13 have a warning about other missing DLLs. In 12 of them DLLs of the host are missing, again those of OBS Studio most often. One of the 12 is a patch for a mod that has to be there already. In 2 the author forgot some: a `libcurl.dll` without its `z.dll`, and Qt from MSYS2 without the seven DLLs that it needs. The second one has no other error, so its build would now pass.
- pefile finds one more missing `vcruntime140.dll`. It belongs to a DLL without any function to call, which the report names under "not checked".

The price can be lower. In both forgotten cases a DLL is missing for a library that the plugin brings, and not for the plugin itself. In the 23 releases where it belongs to the host, the plugin itself needs it. So a missing DLL is an error again if only such libraries need it, which are DLLs that another file of the package loads.

This was found with these two rounds, so they cannot test it. Rule for a third round, written down on 26 December and put into this repository before any of these releases was downloaded: the next 60 from the same list, from place 914 on, with this code. Everything else is as in the second round.

Results, 26 December. The 60th was at place 1,598. The zips up to place 936 had been downloaded with the second round, which goes on until a group of 24 is finished. Nobody had looked at their reports.

- 27 releases have an error, all about the Visual C++ runtime. None is about a DLL of the host. No statement in the reports is wrong, and pefile finds the same missing DLLs.
- 9 have a warning about other missing DLLs. In 8 of them DLLs of the host are missing. In 2 the author forgot one or left it to the user, a driver library and a build of libcurl. The plugin itself needs both, so they are warnings.
- Nothing was an error only because of the new rule. So this round shows that it does no harm, and only the two releases it was made from show that it helps.

In all three rounds 80 of the 163 releases lack the Visual C++ runtime.

### Is the rule about libraries worth it?

Since 0.3.0 a missing DLL is an error in a package without a program if only a library in the package needs it. In 163 releases this happened twice. Both times it was right, and one of the two builds would have passed without it. In the 31 releases that lack DLLs of the host, no library needed one of those. That is too little to decide, and a mistake is easy to imagine: `Qt6WebSockets.dll` needs `Qt6Network.dll`, which OBS Studio has and a plugin that ships the first one may not ask for.

Rule, written down on 26 December and put into this repository before any of these releases was downloaded:

- The list is made as above from October and November 2026, with seed 20270107. It has 3,689 addresses, and its SHA-256 is `b1c31280aa209f631fa1681f07ce3c58e70cdf1b43ab1e449166864083bb0141`. Repositories of the earlier lists can be in it again, with a newer release.
- The first 3,000 places are looked at, or all if there are fewer. Every release counts in which this rule alone makes an error. pefile finds them, not rscleanpc.
- *Host* and *own* are decided as in the first round.
- The rule stays if there are at least three releases of the *own* kind and fewer of the *host* kind. If not, it goes, because a wrong error stops a build, and without the rule the DLL is still named in a warning.
- The same releases are used for a second question. 0.3.0 and the new code check every one that has Windows files. Every difference between the reports is read and explained from the files.

Results, 26 December. 240 of the 3,000 releases have such a DLL and no program, 513 have a program, 177 have only .NET, and 2,070 have no Windows files or could not be opened.

- In none of the 240 is there an error that comes from this rule alone. 21 lack DLLs other than a runtime, and in each of them a plugin itself needs these DLLs. In 12 of the 240 the package has a library that another DLL loads.
- So the rule goes, as written down above. In 403 releases it was used twice. What a library lacks is a warning again.
- 0.3.0 and the new code gave the same report for all 930 releases with Windows files, to the last character. With 0 of 930 the share of such releases that they report differently could still be up to 0.3% (one-sided 95% limit).

## Releases that were never looked at, 0.3.4

Rule, written down on 26 December and put into this repository before any of these releases was downloaded:

- The questions are how often each kind of error and warning shows up, how many are wrong, and how often a path is too long for Windows, which made versions before 0.3.3 stop.
- The list comes from GH Archive, all 720 hours of April 2026, which no earlier sample used. Only the newest release of each repository in that month counts. From it one zip of 5 KB to 300 MB is taken whose name mentions no other system, no source and no symbols. Names with "win" come first, then those with "64", then the first by name. Of several zips with the same name except for numbers only the first counts.
- A repository is left out if it is in Scoop's Main or Extras or in winget at the commits named above, or if GH Archive has any release of it from 1 May to 24 December 2026. Every earlier sample came from one of these, so nothing can come back. The price is that projects with later releases are missing, and those are the ones that are still worked on.
- The list is sorted by repository and shuffled by Python's `random` with seed 20270108. It has 16,555 addresses, and its SHA-256 is `cb8229b927e665dad03d4ed234fee8d6c05f1e15db0de5cfee8e76da412e4a10`.
- The first 300 releases with a Windows program or DLL are the sample. pefile decides that. Zips that cannot be downloaded or read are counted and not replaced.
- Every zip is checked without any option. What counts as wrong, and the second script with pefile and delvewheel's list, are as in the samples before. More than 1 in 50 releases with a wrong error is too many.
- A path is too long if it has 260 characters or more. Two folders are looked at: `D:\a\NAME\NAME\dist\`, where a workflow on GitHub would have the release of the repository NAME, and `C:\Users\somebody\Downloads\`, with a folder that has the name of the zip.

Results, 26 December. The 300th was at place 748. 154 of the 748 downloads no longer exist or failed, one is not a zip, and 293 have no Windows files. The 300 have 8,264 Windows files.

| 300 releases | |
|---|---|
| no error and no warning | 172 |
| with an error | 72 |
| the Visual C++ runtime is missing, and there is no installer for it | 69 |
| another DLL is missing | 4 |
| a DLL is for another processor | 1 |
| with a warning | 47 |
| a DLL or plugin that no program needs will not work or load | 17 |
| the runtime is older than the compiler | 15 |
| a DLL is missing that is only needed later or by such a DLL | 11 |
| .NET is not in the package | 9 |
| Visual C++ 2005 or 2008 | 2 |
| `opencl.dll`, which only Windows 11 has | 1 |
| debug files that nobody may ship | 1 |
| exit code 2, because there are only .NET DLLs | 18 |
| exit code 2, because the only such file is a Linux kernel for arm64 | 1 |

- No error is wrong. With 0 of 300 the true rate could still be up to 1.0% (one-sided 95% limit). pefile finds every DLL named in them as imported and missing. The names that only the second script calls missing are parts of Windows 10 that delvewheel's list does not have, such as `d3d12.dll` and `gdiplus.dll`.
- No warning says something that is not true of the files. The imports, the versions of the runtimes and compilers and the .NET settings were read again with pefile and Python. No sound file was called unreadable. The slowest zip took 4.7 seconds.
- One warning gave bad advice. It told the author to ship `opencl.dll`, which [comes with a graphics driver](https://github.com/KhronosGroup/OpenCL-Docs/blob/main/OpenCL_ICD_Installation.txt). The same report named `nvencodeapi64.dll` without saying that [NVIDIA's driver installs it](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html). A test failed first. After the fix the reports of all 593 zips that could be opened are the same, except for these two places.
- 7 of the 300 are made for macOS, though their names do not say so. 6 of them have an error or a warning about files for Windows that some package brought along. That is true of the files and of no use to anybody.
- Rules that found nothing here: a missing `qwindows.dll`, the crash in `std::mutex`, a DLL that lacks a function, a DLL in the wrong folder and a missing part of .NET.
- No path is too long, in either folder. The longest one in a package has 205 characters, and half of the packages have none over 31. With 0 of 300, up to 1.0% of such releases could still have one. So the mistake that 0.3.3 fixed was rare.

## What the makers say

26 December. 0.3.4 had found bad advice for `opencl.dll` by chance, so the advice for the DLLs that rscleanpc knows by name was compared with what their makers write. The tests came first, and most of them failed.

| DLL | What the maker says | Before |
|---|---|---|
| `vcomp140.dll` | [only an import library](https://learn.microsoft.com/cpp/parallel/openmp/reference/openmp-library-reference), the DLL has to be shipped | link with `/MT`, or ship it |
| `vcamp140.dll` | [cannot be linked statically](https://learn.microsoft.com/archive/blogs/nativeconcurrency/deploying-apps-built-with-c-amp) | the same |
| the runtime for a C++/CLI file | [no static library supports `/clr`](https://learn.microsoft.com/cpp/dotnet/library-support-for-mixed-assemblies) | the same |
| `libomp140.x86_64.dll` | [not redistributable](https://learn.microsoft.com/cpp/build/reference/openmp-enable-openmp-2-0-support) | ship it |
| DLLs of some versions of Windows | [load them later and ask whether they are there](https://learn.microsoft.com/windows/win32/api/libloaderapi2/nf-libloaderapi2-queryoptionaldelayloadedapi) | ship them, or raise the oldest Windows |
| `directml.dll` | [there is a package for shipping it](https://learn.microsoft.com/windows/ai/directml/dml-version-history) | ship it, without the package |
| `d3dx9_43.dll`, `d3dx10_43.dll`, `d3dx11_43.dll` | [may be shipped from a NuGet package](https://www.nuget.org/packages/Microsoft.DXSDK.D3DX) | tell users to install the old DirectX |
| `d3dcompiler_33.dll` to `_43`, `d3dcsx`, `xapofx1` | [parts of the old DirectX](https://learn.microsoft.com/gaming/gdk/docs/features/common/packaging/packaging-framework-packages) | ship them |
| `nvcuvid.dll`, `nvofapi64.dll`, `nvml.dll` | the driver has them ([video](https://docs.nvidia.com/video-technologies/video-codec-sdk/11.1/nvdec-video-decoder-api-prog-guide), [optical flow](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html), [NVML](https://docs.nvidia.com/deploy/nvml-api/nvml-api-reference.html)) | ship them |
| `jvm.dll` | [its folder has to be in `PATH`](https://www.oracle.com/java/technologies/jni-j2sdk-faq.html) | users need Java |

Nothing had to change for the Vulkan loader, `amdhip64`, `wpcap.dll` (Npcap puts it into the system folder unless users say no), Python, the Windows App Runtime and `qwindows.dll`.

- "Raise the oldest Windows" was no help for 228 DLLs that Windows 10 22H2 or an early Windows 11 has and 25H2 does not, such as `p2p.dll` and `winfax.dll`.
- `vccorlib140.dll` still got the advice with `/MT` in 0.3.5, because nothing was found about a static version of it. None of the new advice was tried on a real Windows. Both came with 0.3.6, see the next part.
- 0.3.4 and the new code were compared on 725 zips from three lists of Scoop, picked at random, up to 60 MB each. The exit code is the same for all of them. The report differs for four: one needs `vcomp140.dll`, and three have C++/CLI files.
- `libgfortran`, `libquadmath`, `libssp` and `libatomic` count as a runtime of MinGW now. So a plugin without them has an error and no longer a warning, like for `libgcc`. None of the 725 has such a case.

The source was also read from start to end again. One mistake came out of it: the version of .NET Framework in an `.exe.config` was copied into the report as it was, with line breaks and commands for the terminal. A test failed first.

The changed lines were changed on purpose again, 215 changes in all. 12 were not noticed. Tests were added for 9, and the other three make no difference.

### The advice on a real Windows

Later on 26 December, for 0.3.6. `tests/start/advice.ps1` builds small programs that follow the advice of 0.3.5 or do not, and the job `start` runs them in the container without the Visual C++ runtime:

| Program | Windows | rscleanpc |
|---|---|---|
| OpenMP, built with `/MT /openmp` | 0xC0000135 | error |
| the same with `vcomp140.dll` | starts | no errors |
| OpenMP, built with `/openmp:llvm` | 0xC0000135 | error |
| C++/CLI | 0xC0000135 | error |
| the same with the runtime | starts | no errors |
| C++/CX, which needs `vccorlib140.dll` | 0xC0000135 | error |
| the same with the runtime | starts | no errors |
| needs `p2p.dll`, which this Windows does not have | 0xC0000135 | warning |
| the same with `/DELAYLOAD`, and it asks for the DLL first | starts | warning |
| needs `jvm.dll`, without Java in `PATH` | 0xC0000135 | error |
| the same with `bin\server` of Java 17 in `PATH` | 0xC0000135 | error |
| the same with `bin` and `bin\server` in `PATH` | starts | error, unless `--allow jvm.dll` is used |
| Visual C++ 2008 style, without a manifest, `msvcr90.dll` next to it | 0xC0000142 | no errors |
| the same with a manifest and the DLL in the folder `Microsoft.VC90.CRT` | starts | no errors |
| built for .NET Framework 2.0, with a line for version 4 in its `.exe.config` | starts | no warning |

Three pieces of advice were wrong or incomplete:

- The compiler refuses `/MT` together with `/ZW` (error D8016), as it does with `/clr`. So the advice with `/MT` was wrong for `vccorlib140.dll`.
- `jvm.dll` lies in `bin\server` and needs a DLL from `bin`. The report named only the first folder. [Oracle names both](https://www.oracle.com/java/technologies/jni-j2sdk-faq.html), with the folder names of an older Java.
- For a missing `msvcr90.dll` the advice was to put it next to the program. [Without a manifest that does not work](https://learn.microsoft.com/previous-versions/visualstudio/visual-studio-2008/ms235299(v=vs.90)), and with one the DLL has to be in a folder with the name of its assembly. The same goes for MFC, ATL and OpenMP of Visual C++ 2005 and 2008. The report names the folders now.

A program with `msvcr90.dll` next to it and no manifest is still not reported. It fails on every PC, also on that of its author, so an error would say nothing new.

The other sentences after "fix:" were compared with Microsoft's documentation:

- `dotnet publish --self-contained` without `-r` makes a program for [the system it runs on](https://learn.microsoft.com/dotnet/core/tools/dotnet-publish), so a build on Linux would not help. The report names the processor now, as in `-r win-x64`.
- A program for .NET Framework 2.0 to 3.5 [can run with version 4](https://learn.microsoft.com/dotnet/framework/migration-guide/how-to-configure-an-app-to-support-net-framework-4-or-4-5) without a new build.
- An old runtime next to newer programs: the advice agrees with [what Microsoft supports](https://learn.microsoft.com/cpp/porting/binary-compat-2015-2017).

Winbindex has nothing from install images of Windows 11 26H1 or 26H2 yet (looked up on 26 December for `ntdll.dll`, `kernel32.dll` and `d3d12.dll`). For 26H1 it has updates only, and no 26H2 at all. Microsoft says that 24H2, 25H2 and 26H2 have [an identical set of system files](https://support.microsoft.com/help/5121794). The two images in the list are not quite the same: for x64 14 names are only in the one of 24H2 and 47 only in the later one of 25H2. The list of 25H2 is the closest one for 26H2, so `--windows 11-26H2` ends with a message that says to use 25H2.

The changed lines were changed on purpose again, 124 changes. One was not noticed, and it makes no difference.

For 0.3.7 the same script tries these as well:

| Program | Windows | rscleanpc |
|---|---|---|
| uses `msvcp140.dll` and `vcruntime140.dll`, without them | 0xC0000135 | error |
| the same with these two | 0xC0000135 | error |
| the same with `vcruntime140_1.dll` too | starts | no errors |
| loads `plugins\plugin.dll`, which needs `vcruntime140.dll` | does not find it | warning |
| the same with the runtime next to the program | starts | no errors |
| the same with the runtime next to the plugin | does not find it | no errors |
| loads the plugin with `LOAD_WITH_ALTERED_SEARCH_PATH` | does not find it | warning |
| the same with the runtime next to the program | does not find it | no errors |
| the same with the runtime next to the plugin | starts | no errors |
| for x64, uses a DLL for x86 that has only data | starts | no errors |
| the same, and the DLL has a function that nothing calls | 0xC000007B | error |
| the same, and Windows calls that function first | 0xC000007B | error |

So the two ways to load a plugin look in different folders, and nothing in the files shows which one a program takes. That is why the report names both.

## Is the advice right? 0.3.6 on new releases

0.3.4 had no wrong error in 300 releases, and still 0.3.5 and 0.3.6 had to correct what the reports recommend. So this round also follows every "fix:" line.

Rule, written down on 26 December and put into this repository before any of these releases was opened:

- The list comes from GH Archive, all 2,160 hours from January to March 2026, which no earlier sample used. Only the newest release of each repository in that time counts. One zip of 5 KB to 300 MB is taken from it whose name mentions no other system, no server, no source and no symbols. Names with "win" come first, then those with "64", then the first by name. Of several zips with the same name except for numbers only the first counts.
- A repository is left out if it is in Scoop's Main or Extras or in winget at the commits named above, or if GH Archive has any release of it from 1 April to 24 December 2026. Every earlier sample came from one of these. The price is again that these projects are no longer worked on.
- The list is sorted by repository and shuffled by Python's `random` with seed 20270109. It has 43,035 addresses, and its SHA-256 is `33f8766b9c2ef97282cc90db3d05060a9d6af2c77d85d26a5b8de9398a2762b3`.
- The names of the files in each zip decide its group, as in the fourth sample: Unity, Unreal, Godot (a `.pck` file) and small engines, which include SDL here. The first 40 of each of the three and the first 100 with a small engine are taken, and the first 80 others with a Windows program or DLL. The sample ends at place 6,000 if a group is not full by then. A zip that cannot be downloaded or read is counted and not replaced.
- What counts as a wrong error or a wrong warning, and the second script with pefile and delvewheel's list, are as in the samples before. More than 1 in 50 releases with a wrong error is too many.
- A "fix:" line is split into the ways that it offers. Each way is followed to the letter for each finding:
  - "Put it next to ..." is followed with the real DLL, for the same processor, from Microsoft's or MSYS2's packages. A script that knows only the folder of the program and Windows then looks for everything that the program loads at its start. A DLL that is still missing and not named in the report makes the advice *incomplete*. The advice is *wrong* if nobody may ship the DLL, or if Windows would not look there.
  - "Link the runtime into your program" is wrong if a file that needs the runtime is not the author's own, like the DLL of a library that comes finished, or if its compiler cannot do that. The names, the version blocks and other releases with the same file show whose it is.
  - `--allow` has to make the finding go away and nothing else.
  - What it says about other installers and packages is compared with the pages of their makers.
- If more than 1 in 50 findings have wrong or incomplete advice, it is corrected, with a failing test first.

Five mistakes were found while this was prepared, before the first download. They stay in 0.3.6 for the measurement and are counted like the others:

- Microsoft's `msvcp140.dll` needs `vcruntime140_1.dll`. An x64 program that imports only `msvcp140.dll` and `vcruntime140.dll` still does not start with those two next to it.
- In the same way `libstdc++-6.dll` and `libgcc_s_seh-1.dll` of MSYS2 need `libwinpthread-1.dll`.
- `d3dcompiler_43.dll` may be shipped. It is in the same NuGet package as `d3dx9_43.dll`.
- When a finished DLL such as one of Qt needs the runtime, `/MT` for the program does not help.
- What a plugin in a folder of its own lacks was to go next to the plugin. Windows [looks in the folder of the program](https://learn.microsoft.com/windows/win32/dlls/dynamic-link-library-search-order) and in that of the plugin only if the program asks for it.

Results, 26 December. The list ran up to place 6,000. 1,406 of these addresses no longer exist, 1,971 zips have no Windows files, and there was only one Unreal release. That made 205 releases, 125 of them with a game engine, with 11,080 Windows files.

| 0.3.6 | Unity | Godot | Unreal | Small engines | Others | All |
|---|---|---|---|---|---|---|
| releases | 40 | 20 | 1 | 64 | 80 | 205 |
| with an error | 1 | 0 | 1 | 23 | 19 | 44 |
| with a warning and no error | 7 | 1 | 0 | 11 | 11 | 30 |
| with a wrong error | 0 | 0 | 0 | 0 | 0 | 0 |
| with a wrong warning | 0 | 1 | 0 | 0 | 0 | 1 |

- pefile finds every DLL named in the errors as imported and missing. What only the second script calls missing is part of Windows 10, such as `d3d12.dll` and `shcore.dll`. With 0 of 205 the true rate of wrong errors could still be up to 1.5% (one-sided 95% limit).
- The wrong warning looked right to pefile as well. An x64 DLL needs `icudt64.dll`, the data of ICU, and that one was built for x86. When such a pair was tried in the container, the program started and could read the data. [Wine had the same mistake](https://bugs.winehq.org/show_bug.cgi?id=39319). In a program that needs ICU itself it would have been an error. The first attempt to allow it was too generous: when the DLL has a function that nothing calls, Windows refuses it. Since 0.3.7 a DLL for x86 fits an x64 program if it has no code at all and no imports.
- In three releases the only errors are about the launcher templates of setuptools in a bundled Python. They are right by the rule above, and they stop a build for programs that nobody starts there. The fifth sample had three more. So these files are left out now.
- The reports have 93 errors and warnings, and 37 of them, or 40%, have wrong or incomplete advice:

| What was wrong with the advice | Cases |
|---|---|
| `/MT` or `-static`, for files that come finished | 33 |
| next to a plugin, where Windows may not look | 9 |
| `vcruntime140_1.dll` was not named | 3 |
| "Build the Release configuration", for a finished debug DLL such as `SDL2d.dll` | 3 |

- Another 13 say that the packaged runtime is too old and recommend "the ones that come with your newest compiler". 11 of these packages are Python programs and 2 have a Java, so their authors may have no compiler. The report names the version that is needed now.
- The other advice held: the .NET versions and processors are those in the settings, the missing files of .NET programs are really missing, and `--allow` removes what it names.

All of this is corrected in 0.3.7. A test failed first for each. On the same 205 releases the errors and warnings are the same as before, apart from the setuptools templates and the data of ICU, and following the advice again leaves nothing missing.

Limits: `/MT` is still recommended without a condition when only the program itself needs the runtime, because nothing in the file shows whose it is. What MinGW's DLLs need was read from MSYS2 only.

Rule for a second round with 0.3.7, written down on 26 December and put into this repository with the code before any of these releases was opened: the same list from place 6,001 to 10,000, with the same groups and numbers, but only the first 40 others. Everything else is as above.

Results, 26 December. 128 releases, 88 of them with a game engine: 33 Unity, 21 Godot, 2 Unreal and 32 with a small engine. One zip is encrypted. 946 addresses no longer exist.

- 16 releases have an error and 19 a warning and no error. pefile and the second script agree with all of them. No package has a DLL for another processor that the rule about ICU would change. With 0 of 128 the true rate of wrong errors could still be up to 2.3%.
- Two of the 65 errors and warnings have wrong advice, both in one release. A Python program for x64 brings DLLs for x86 that nothing there can load, and what they lack was to go next to the program too. A runtime for x86 has the same name as the one for x64, so that could even break the program. The folder of the program is only named now when it has a program for the same processor. On all 333 releases of both rounds this and the rule about ICU change the reports of two, those that they were made for.
- "Put it next to ..." was followed for the 30 cases that have it, and nothing was left missing. Three of them name `vcruntime140_1.dll` or `libwinpthread-1.dll`, which the program does not ask for itself.

## Is the reason right? 0.3.7 on new releases

The last two rounds looked at the errors and at the "fix:" lines. Nobody had checked the sentences after "why:" one by one, and a report with a wrong reason sends its reader to the wrong file.

Rule, written down on 26 December and put into this repository before any of these releases was opened:

- The list comes from GH Archive, all 2,208 hours from October to December 2025, which no earlier sample used. Only the newest release of each repository in that time counts. One zip of 5 KB to 300 MB is taken from it whose name mentions no other system, no server, no source and no symbols. Names with "win" come first, then those with "64", then the first by name. Of several zips with the same name except for numbers only the first counts.
- A repository is left out if Scoop's Main or Extras or winget has a download from it on 26 December. The earlier samples from GH Archive had only releases from 2026, so none of those can come back, but an older release of the same project can. That does no harm here, because no earlier sample looked at the reasons. (The first version of this rule left out projects with a later release. The page of GitHub that shows this cannot be read from here, so this was taken back after the names of the files in 2,003 zips had been read, and before the first download.)
- The list is sorted by repository and shuffled by Python's `random` with seed 20270110. It has 41,206 addresses, and its SHA-256 is `52be90d148aa94f4dbe7597a4f25665114bcd4d9da847c24c850bf6e7764eb9a`.
- The names of the files in each zip decide its group, as in the last sample. The first 40 Unity, 40 Unreal, 40 Godot and 100 small-engine releases are taken, and the first 60 others with a Windows program or DLL. The sample ends at place 8,000 if a group is not full by then. A zip that cannot be downloaded or read is counted and not replaced.
- Every zip is checked with 0.3.7 and without any option. Each "why:" line is split into its statements, and each statement is compared with the files by a script with pefile and dnfile, which knows nothing of rscleanpc, and where that does not settle it by reading the files. What it says about Microsoft, Qt or others is compared with their pages.
- A statement is *wrong* if the files, a page of the maker or a program that was started for this repository contradict it. It is *not shown* if it names a cause and the files show neither that one nor another.
- If a reason of the report has fewer than five cases in the sample, more are looked for in the other releases of the list up to the same place: the next 300 of the group "others" are checked, and only the lines with such a reason are read.
- Every cause of a wrong statement is corrected, with a failing test first. If more than 1 in 50 lines are wrong, a second round follows with releases that nobody has opened.

These doubts came up while the sentences were read for this, before the first download. They stay in 0.3.7 for the measurement:

- "Nothing in the package shows that users run the installer": only the programs are searched for its name, not a README or a script.
- "No file in the package mentions it", about `qwindows.dll`: that was never looked up in the package.
- "Only Visual Studio installs them", about debug DLLs: `ucrtbased.dll` [is part of the Windows SDK](https://devblogs.microsoft.com/cppblog/introducing-the-universal-crt/), which can be installed alone.
- "An x64 program can only load x64 DLLs": 0.3.7 itself knows an exception.
- "Whatever needs them will not work", about DLLs that no program needs at its start: some are only loaded when a certain function is called, so the rest of the file may work.
- "It was built with another version of this DLL": that is a guess from a missing function.
- "The program that loads this DLL would have to bring it": the author may as well have forgotten it.

Results, 26 December. 84 of the hours in the archive have no release with a zip. The list was read up to place 8,000. 1,832 of these addresses no longer exist, and 2,908 zips have no Windows files. There were only 35 Godot and 2 Unreal releases, so the sample has 237 releases, 177 of them made with a game engine. All could be downloaded. 151 "why:" lines are in 83 of the reports.

| What the line says | Lines | Wrong | What was wrong |
|---|---|---|---|
| the Visual C++ runtime is missing | 61 | 0 | |
| .NET is not in the package, and users get a message without it | 28 | 6 | the settings say `"rollForward": "Major"`, so a newer .NET will do as well |
| a DLL is missing | 17 | 0 | |
| nobody needs these DLLs at the start | 14 | 1 | "Not in the package": it was there for another processor |
| the runtime is older than the compiler | 12 | 0 | |
| a DLL is in another folder | 6 | 0 | |
| Windows Server has the runtime of 2005 or 2008 | 5 | 0 | |
| only Visual Studio installs the debug runtime | 4 | 4 | the Windows SDK has `ucrtbased.dll` too |
| a DLL lacks a function | 2 | 0 | |
| .NET Framework 3.5, a DLL that some versions of Windows have | 2 | 0 | |

- So 11 of 151 lines are wrong, or 7%. For one more, a patch for a game that lacks `libcrypto-1_1.dll`, the files do not show whether the program brings it.
- `rollForward` is in the project templates of MonoGame, and all 6 are such games. The author who followed the report would have told users to install .NET 6, which is no longer supported, although .NET 8 or 10 is enough. [Microsoft describes the setting](https://learn.microsoft.com/dotnet/core/versions/selection).
- Windows Server has the runtime of 2005 and 2008 for x86 as well, which most of these programs need. The log of the job `start` shows the folders.

Sixteen reasons had fewer than five cases. 300 more releases had 14 lines with one of them. That was still not enough for most, so another 1,200 were checked, which the rule did not ask for. One of them could not be downloaded, so in all that is 1,736 releases.

- 26 lines in one release said that plugins of Qt "will not work", because `Qt5Core.dll` lacks functions. The package has two programs, each with its own `Qt5Core.dll` from another compiler. The plugins belong to the second one and were compared with the first. So these were wrong warnings, and not only wrong reasons.
- `MonoMod.RuntimeDetour.HookGen.dll`, which mods for Unity games bring along, "needs .NET Framework 3.5". It is built like a program but used as a library, and what loads it has its .NET already. Two releases have it.
- Three lists name DLLs that are only loaded when they are used, such as those of one kind of camera in `OVRPlugin.dll`. "Whatever needs them will not work" is not true there.
- In the two releases that have an installer of the runtime, no text or script names it. The other reasons that were found are right.
- In none of the 1,736 is `qwindows.dll` missing, and none has the runtime that crashes in `std::mutex`. So those two sentences were only compared with the documentation.
- That Windows 11 has `opencl.dll` and since 24H2 `vulkan-1.dll` is only known from the list of rscleanpc. No page of Microsoft was found that says so.

All of this is corrected in 0.3.8, with a failing test first:

- A plugin is compared with the DLLs of the nearest program above it.
- "or a newer one" follows the .NET version when the settings allow that.
- A DLL that is there for another processor is listed with "only there for x64".
- A .NET file that ends in `.dll` gets no warning about its .NET Framework.
- The sentences from the list of doubts say only what was looked at. For example "The installer is in the package, but no program there seems to run it."

On the 237 releases and on the 503 others that have such a line, no error and no exit code changed, and the headlines of the warnings differ only where they are meant to.

Rule for a second round with this code, written down on 26 December and put into this repository with it before any of these releases was opened: the same list from place 8,001 to 14,000, the first 30 Unity, 30 Unreal, 30 Godot and 70 small-engine releases and the first 40 others. Everything else is as above. No further releases are taken for rare reasons.

Results, 27 December. 1,337 of the 6,000 addresses no longer exist. There were only 23 Godot and 4 Unreal releases, so the sample has 167 releases, 127 of them made with a game engine. 71 of the reports have 107 "why:" lines.

- None of the 107 is wrong. With 0 of 107 the true rate could still be up to 2.8% (one-sided 95% limit).
- But four errors in two releases are wrong. Both are games made with Unreal Engine 4.26 and 4.27. They need `xinput1_3.dll`, `d3dcompiler_43.dll` and two more of the old DirectX, and the report said that they will not start. The package has `UE4PrereqSetup_x64.exe`, which was taken for an installer of Visual C++ only. It was unpacked with 7-Zip and msitools: a step named `InstallDirectX` brings nine DLLs of the old DirectX, and Visual C++ is in it for x86 as well as x64. The small exe at the top looks for `XINPUT1_3.DLL`, calls it "DirectX Runtime" and asks whether to install it.
- Two of 167 is less than 1 in 50, but these games are what the tool is for. Since 0.3.8 the DLLs in that installer get the same note as the runtime when a program names the installer.
- `UEPrereqSetup_x64.exe` of Unreal Engine 5 was in none of these packages, so nobody has looked into it. A game that needs one of those DLLs and has that installer still gets an error.
- `DXSETUP.exe`, which some games bring along, is not known either. Of the five releases in all rounds that lack a DLL of the old DirectX, the other three have no installer at all.

## Are the notes right? 0.3.8 on new releases

The errors, the "why:" lines and the "fix:" lines have each had a round of their own. The lines under "not checked" never had one. They matter when a report has no error, because they say what a clean result does not cover.

### The installer of Unreal Engine 5

27 December, before the round. `UEPrereqSetup_x64.exe` was fetched from four releases made with Unreal Engine 5.3, 5.4, 5.5 and 5.5, and unpacked with 7-Zip and msitools. Nothing was run. In all four a step named `InstallDirectX` carries nine DLLs of the old DirectX for x64 and x86. They are the same files in all four, and the same names as in the installer of Unreal Engine 4. Visual C++ is in it for both processors too. The small exe at the top of these games names the installer and asks "Would you like to install them now?". The one of 5.3 looks for `XINPUT1_3.DLL` and `vcruntime140_1.dll`. In those of 5.4 and 5.5 only `vcruntime140_1.dll` is left, but a new Windows does not have that one either, so the question comes there too.

So a game with this installer gets a note about the old DirectX and no error now, like one made with Unreal Engine 4. The engine itself no longer needs those DLLs in 5.4 and 5.5: the two games that were read load `XINPUT1_4.dll`. A plugin may still need them. Versions 5.0 to 5.2 and those after 5.5 were not looked at.

### The rule

Written down on 27 December and put into this repository before any of these releases was opened, apart from what is said at the end of this list:

- The list comes from GH Archive, April to June 2025, which no earlier sample used. That is 2,182 hours, because two of 12 June are not in the archive. Only the newest release of each repository in that time counts. One zip of 5 KB to 2 GB is taken from it whose name mentions no other system, no server, no source and no symbols. Names with "win" come first, then those with "64", then the first by name. Of several zips with the same size and the same name except for numbers only the first counts. Earlier lists did not look at the size, so of all games in a `Windows.zip` they had one.
- No repository is left out. An older release of a project from an earlier sample can come back, and that does no harm, because no sample looked at these lines or for the installers of DirectX.
- The list is sorted by repository and shuffled by Python's `random` with seed 20270111. It has 45,623 addresses, and the SHA-256 of the addresses is `7e50e0d12ec3ba484db578c1124966c38ae952215a25d07759b30cb8280048b7`.
- The names of the files in each zip decide its group, as in the last samples. The first 40 Unity, 40 Unreal, 40 Godot and 100 small-engine releases are taken, and the first 80 others with a Windows program or DLL. Zips over 300 MB only count for Unreal. The sample ends at place 8,000 if a group is not full by then. A zip that cannot be downloaded or read is counted and not replaced.

For the lines under "not checked":

- Every zip is checked with the code of this commit and without any option. A script with pefile and dnfile, which knows nothing of rscleanpc except its two lists of names, works out each line again: the numbers, the example and the reason. It also says when a line should be there and is not. Where the two differ, the files are read.
- A line is *wrong* if a number, a name or a reason in it is not true. It is *missing* if the files give a reason for it and the report says nothing.
- If more than 1 in 50 lines are wrong or missing, a second round follows with releases that nobody has opened. Every cause is corrected, with a failing test first.
- A line that has fewer than five cases in the sample is only as well tested as that, and the results say so.

For `DXSETUP.exe` and `dxwebsetup.exe`, Microsoft's installers of the old DirectX:

- The names of the files are read for every zip in the whole list, not only up to place 8,000. Every release with one of the two is downloaded, up to 2 GB, and checked. The sample above shows how many games need such a DLL at all.
- What counts is a release in which the report names a missing DLL of the old DirectX and one of the two installers is in the package. Copies of one program count once.
- With three or more of them the installer is treated like `vc_redist`: a warning in place of the error, and a note if a program names the installer. With fewer the result is written down here and nothing changes.
- `DXSETUP.exe` installs what is in the `.cab` files next to it, and Microsoft [tells developers to leave out those that they do not need](https://learn.microsoft.com/windows/win32/dxtecharts/directx-setup-for-game-developers). So it only counts for a DLL whose `.cab` is there. `dxwebsetup.exe` downloads all of them.

Two doubts came up while the script was written. They stay in the code for the measurement:

- "625 .NET files: rscleanpc does not look at the native DLLs they call" counts only files without native code. The package behind that number, which is not in the sample, has 135 more .NET files that were compiled in advance, and nobody looks at what those call either.
- "Drivers or boot programs" goes by one field in the header of a file. A normal DLL can have the same value there.

While Unreal Engine 5 was searched for, the names of the files in 957 zips over 60 MB from the first six days of April had been read. Two of them have `dxwebsetup.exe`, both visual novels with the same engine, and five have `UEPrereqSetup_x64.exe`. None of the 957 was checked with rscleanpc.

Results for DirectX, 27 December. The file names of 34,327 zips could be read. 11,168 addresses no longer exist and 128 failed for other reasons. About 18,100 of the zips have Windows programs or DLLs, and nine have one of the two installers:

- Two of the nine lack a DLL of the old DirectX. Both are visual novels made with Ren'Py, with the same `libGLESv2.dll` for x86, and the report already has only a warning there. The other seven do not need any such DLL, or no file in them says so. Two of them are collections of installers.
- In the sample three of 275 releases lack such a DLL, and one of the three has the installer.
- So it stays as it is. An author who brings `DXSETUP.exe` and gets an error for `d3dx9_43.dll` can use `--allow`.
- 90 of the 98 Unreal releases in the list have the prerequisites installer, 87 of them `UEPrereqSetup_x64.exe`. None of the 17 in the sample needs the old DirectX, so what the program now knows about that installer changed no report there.

Results for the lines under "not checked". The sample has 40 Unity, 17 Unreal, 38 Godot, 100 small-engine and 80 other releases, 275 in all with 11,466 Windows files. The Unity group was full at place 1,936 and the others at 227. All could be downloaded. 125 of the reports have 207 such lines:

| What the line is about | Lines | Wrong |
|---|---|---|
| .NET files whose native calls are not followed | 79 | 7 |
| API sets that rscleanpc does not know | 37 | 0 |
| DLLs that use DLLs from other folders | 36 | 0 |
| installers and archives that are not opened | 24 | 0 |
| an installer of the runtime that a program names | 15 | 0 |
| files that are named like programs and are none | 5 | 0 |
| DLLs that a library for .NET Framework refers to | 4 | 1 |
| settings that ask for a .NET runtime | 3 | 0 |
| drivers | 2 | 0 |
| files for another processor | 2 | 0 |

- 8 of 207 are wrong, or 4%, so there is a second round. No line was missing.
- The seven are the first doubt from above. Between 2 and 141 .NET files with native code were left out of the number. Most were compiled in advance and belong to .NET itself, in games made with MonoGame or Godot.
- In the eighth, a package has the same program for .NET Framework 4.6.2, .NET 6 and .NET 8, each in a folder of its own. The libraries of the one for .NET 8 were taken for those of the one for .NET Framework, so eight DLLs were named that are part of .NET 8.
- The second doubt could not be settled. Both drivers in the sample are drivers.
- One zip came out of its workflow damaged. `Qt6Core.dll`, `Qt6Gui.dll` and three more cannot be unpacked. The report said so and still had five warnings that those DLLs are "not in the package". The only programs are damaged too, so the package was taken for a library, and a missing runtime was an error for its plugins.
- The first version of the script took pefile's limit of 8,192 imported functions for the end of the table and missed DLLs in large Python modules of Qt. rscleanpc was right there.

Nobody went through the errors and warnings of these 275 releases one by one.

All of this is corrected, with a failing test first for each. The number has all .NET files, a program for .NET Framework gets the libraries below its own folder if there are any, and a damaged file counts as a file of the package. Of the 284 releases with the nine above, only the reports of these nine cases and of one more with a wrong number changed.

Rule for a second round with this code, written down on 27 December and put into this repository with it before any of these releases was opened: the same list from place 8,001 to 16,000, the first 30 Unity, 30 Unreal, 30 Godot and 60 small-engine releases and the first 120 others. Several kinds of lines had fewer than five cases, and those about `.deps.json`, about DLLs that only hold data, about the program that a plugin needs and about the templates of setuptools had none. So the next 500 others up to place 16,000 are checked too, and only lines of a kind with fewer than five cases in both samples are read there. The script now also looks for each kind of line where the report has none, except for the installers of the runtime. Everything else is as above.

Results, 27 December. There were 18 Unreal releases, and the other groups were full, the last at place 12,844. That made 258 releases with 11,137 Windows files. One zip is a part of a split one and one is encrypted. The report says so for the first, and names the files for the second. 112 reports have 177 lines.

- One of the 177 is wrong: "27240 installers or archives". That package has 27,238 texts with checksums, each under 100 bytes, whose names end in `.zip`. The first two bytes decide now.
- No line was missing. With 1 of 177 the true rate could still be up to 2.7% (one-sided 95% limit).
- 12 of the 18 Unreal games have a note about their installer. Two of these need `xinput1_3.dll` at their start and got an error from 0.3.8. Both were made with Unreal Engine 5.3, and their installers were unpacked as well: they have the same nine DLLs. So these errors were wrong, and the change above corrects them.

The 500 others have 23 lines of the rare kinds: 7 about files for another processor, 6 about settings, 5 about drivers, 3 about setuptools, and 1 each about `.deps.json` and a DLL that only holds data. 22 are right. The last one is about a DLL from Firefox that exports nothing. The line said that it "only holds data such as icons or texts", but it has only its version in it. What the program looks at is whether anything in the DLL can be called, and the line says that now.

So the lines about `.deps.json` and about data were seen once each, those about libraries for .NET Framework four times, and the one about the program that a plugin needs not at all.

On the 542 releases that are still here, these last two changes make a difference in one report, the one with the checksums. Between 0.3.8 and this code the errors and exit codes changed for three of them: the damaged zip and the two games made with Unreal Engine 5.3.

## Are the errors and warnings right? 0.3.9 on the same releases

In the last round only the lines under "not checked" were compared with the files. Nobody went through the errors and warnings of those 533 releases one by one.

### The rule

Written down on 27 December and put into this repository before any of these errors and warnings was read:

- The releases are the 275 and the 258 of "Are the notes right?", from the same list. The list is made again from GH Archive, and the SHA-256 of its addresses has to be the one that is written there. Which releases are in the samples follows from the names of their files, by the rule from there. A release that is gone since then is counted and not replaced.
- Every zip is checked with 0.3.9 and without any option. One block that starts with `error:` or `warning:` is one finding.
- The findings are put in the order of the list and of the reports, and shuffled by Python's `random` with seed 20270112. The first 120 are read, but no more than three from one release, so that a single package cannot decide the result.
- For each of them the zip is opened and the files are read: with pefile, with dnfile for .NET, and where that does not settle it by looking at texts, scripts and settings in the package. Whether Windows has a DLL is looked up in the list of delvewheel and in Microsoft's pages, and not only in the list of rscleanpc.
- Every finding gets one of four words. *Right*: every sentence is true, and a user with a new Windows would notice the problem. *Harmless*: every sentence is true, but the package shows that no user would notice, for example because the file is a leftover that nothing loads. *Wrong*: a sentence is not true, or an error is about a program that would start. *Open*: the files do not settle it.
- *Wrong* ones are false alarms. The share of them is given for errors and for warnings, with the one-sided 95% limit. The *harmless* ones are counted next to it with their reasons, because whoever gets such a line has to look into it all the same.
- If more than 1 in 50 are wrong, every cause is corrected, with a failing test first, and a second round follows with 100 findings from places after 16,000 of the same list. What makes a finding *harmless* is changed only if the package shows it in a way that a program can read, and if it happens in at least three releases.
- A second script walks through the imports of every program in all 533 releases and names the DLLs that are missing at the start. Where it and the report do not name the same, the files are read. This shows errors that should be there and are not.

For the installer of Unreal Engine 5: the names of the files are read for the whole list, and the version of the engine is taken from the program of each Unreal release that has `UEPrereqSetup_x64.exe`. Up to three installers of each version that was not looked at yet, 5.0 to 5.2 and 5.6 or later, are fetched and unpacked with 7-Zip and msitools. Nothing is run. If a version is not in the list, releases from later months are searched. The question is whether the same nine DLLs of the old DirectX are in it. If one of them is not, the report may no longer count on that version.

For the line about the program that a plugin needs, "whether the plugins fit X, which loads them and is not in the package": all releases of the list up to 100 MB that have a DLL and no program are downloaded in the order of the list, until 40 have this line or the list ends. pefile decides on its own which DLLs import functions from an `.exe` that is not there. A line is *wrong* if no DLL imports from the program that it names or if that program is in the package, and *missing* if there is such an import and no line.

### Results

27 December. The list came out the same, with the same SHA-256, and so did the two samples: 275 and 258 releases, and none of them is gone. 0.3.9 has 95 errors and 150 warnings for 163 of them. The 120 that were drawn are from 95 releases.

| | Errors | Warnings |
|---|---|---|
| drawn | 50 | 70 |
| right | 44 | 28 |
| harmless | 3 | 17 |
| open | 1 | 25 |
| wrong | 2 | 0 |

- So 2 of 120 are wrong, or 1.7%, and both are errors. With 2 of 120 the true rate could still be up to 5.2% (one-sided 95% limit), and for errors alone, with 2 of 50, up to 12%.
- The first one is a false alarm. A program made with cx_Freeze has the runtime in its `lib` folder and Qt with ten helper programs below that. The report said that `QtWebEngineProcess.exe` and the others will not start, because Windows does not look in `lib`. But the start code of cx_Freeze puts `lib` into `PATH`, in all versions from 6.6 to 8.3 that were looked at, and the programs that it starts inherit that. For PyInstaller this was known.
- In the second one the error is right, and one line below it is not. "same for" named a DLL that does not need the missing DLL of the headline, but another one, which "also" names.
- That is not more than 1 in 50, so there was no second round.

What was *harmless*:

- `boost_python311-mt-x64.dll` lacks `python311.dll`, three times. Eight of the 35 Unreal releases have that file, and no other file in them imports it or has its name in it, apart from a list of all files. What uses this library was built with it and imports it. So it is a line under "not checked" now, unless something in the package uses it.
- Six findings are about files for something older that lie next to newer ones: plugins of VLC 2.1 next to VLC 3.0.18, and freeglut and gle for x86 or for old versions of Python in a program for x64.
- Three are about a debug build next to the release build. Leaving it out is what the author should do, so the findings stay.
- The other eight have eight different reasons.

Most of the *open* ones are about a runtime older than the compiler, ten in all, and about the runtime of 2005 and 2008, five. Nobody can see in the files whether a user notices.

The second script looked at 1,161 programs. Every DLL that it finds missing at the start is in the reports too, as a finding or in the line about the installer of an Unreal game, and the reports name none that it does not find. One game was left out, because its zip has a compression that cannot be read, which the report says. pefile stops after 8,192 exported functions, so what it said about missing functions was checked again without it, and none is missing.

The other 125 findings were only compared by a script and not read one by one. That was enough to show two more mistakes:

- For a DLL packed with UPX the report said that DLLs with names such as `this program must be run under win64??$7.dll` are missing. UPX packs the table of the DLLs that a program loads later and leaves its old address behind, where there is something else until the program runs. For three programs in the same release the same table "could not be read", and that alone ends with exit code 2. Windows does not read this table, only the program does. So it is ignored now when it makes no sense and lies where the program can unpack code.
- `wininst-7.1.exe` "will not start". Python up to 3.9 has it in `distutils/command`, as the first part of installers that `setup.py bdist_wininst` makes, and nobody starts it there. At least 14 releases of the whole list have it. 0.3.9 has an error for all of them, and in eight there is no other error. These files are left out now like the templates of setuptools.

All of this is corrected in 0.3.10, with a failing test first. On the 208 releases of the two samples that had a finding or an unread file, only the ones named here changed: the eight with `boost_python` and one each with cx_Freeze, UPX and `wininst-7.1.exe`. After that 0.3.9 and the new code ran on 700 releases that nobody had looked at, from place 16,001 on. One report changed, about `wininst-7.1.exe`.

Unreal Engine. The list has 87 releases with `UEPrereqSetup_x64.exe`, and for 84 of them the program says which version of the engine it was made with: one with 5.0, three with 5.2, one with 5.6, none with 5.1, and the rest with 5.3 to 5.5. More came from February 2023, because 5.1 is older than the list and not newer as the rule expects, and from 2026.

| Version | Installers unpacked | The nine DLLs of the old DirectX |
|---|---|---|
| 5.0 | 3 | all, x64 and x86 |
| 5.1 | 3 | all, x64 and x86 |
| 5.2 | 3 | all, x64 and x86 |
| 5.6 | 1 | all, x64 and x86 |

- They are the same files as in 5.3, by their SHA-256. So nothing changes for `UEPrereqSetup_x64.exe`.
- Of 28 Unreal releases from February, May and June 2026, 21 were made with 5.6 or 5.7, and none of these has that installer. 16 have Microsoft's `vc_redist.x64.exe` in the same folder instead, and the small exe at the top names it and asks "Would you like to install them now?". rscleanpc knows that file, and all 16 get the note and no error. It brings no DirectX, and none of the 21 needs the old one. The other five have no installer at all and lack the runtime, which is an error.

The program that a plugin needs. The list ended before there were 40. It has 2,607 zips up to 100 MB with a DLL and without a program, and 945 of them have a DLL that is not only .NET. Six have the line. They are plugins for PostgreSQL, three times, for Orbiter, for Battlezone and for Open Ephys. All six are right, and pefile finds no other DLL that imports from a program at its start. Eight more only load `node.exe` later, which every module of Node.js does and which is no news.

### The other 125

Later on 27 December the 125 findings that had not been drawn were read as well, by the same rule and from the same packages. The list, the samples and the draw came out the same once more. They are from 95 releases.

| | Errors | Warnings |
|---|---|---|
| read | 45 | 80 |
| right | 40 | 27 |
| harmless | 2 | 38 |
| open | 1 | 14 |
| wrong | 2 | 1 |

- Both wrong errors are about the package made with cx_Freeze from above. For one of them 0.3.10 has a warning. The other one was still wrong in 0.3.10: when a program without that help lacks the same DLL, the helpers were named under "same for" of its error, so they "will not start" again. The same happened with PyInstaller. Now such programs always get a warning of their own.
- The wrong warning is the one with the packed names of UPX, which 0.3.10 no longer has.
- In two packages the reports have names such as `????OCR??.exe`. These zips were made in China. They have the names in an old code page, and in a second field in UTF-8, which rscleanpc did not read. None of the other 206 zips with a finding or an unread file has names that cannot be read. The second field is used now, if its checksum fits the first name. In Japanese and Chinese code pages the second half of a letter can also be a backslash, which was taken for a folder.
- 18 of the 40 harmless ones are plugins of the old VLC in one package, five are `boost_python311-mt-x64.dll` and two are templates of distutils. 0.3.10 leaves out the last seven. Of the other 15, seven are about DLLs that nothing in the package names, such as debug builds and leftovers of a compiler. Three are about plugins of Qt for things that the program does not do, such as databases other than SQLite. The rest have different reasons.
- The open ones are again about a runtime older than the compiler, five, and about the runtime of 2005 and 2008, four.

So 3 of 125 are wrong, or 2.4%. Of all 245 it is five, four errors and one warning, in two of the 533 releases. That is more than 1 in 50 of the findings, so by the rule there is a second round.

Rule for the second round, written down on 27 December and put into this repository before any of these findings was read:

- The same list from place 16,001 to 24,000: the first 30 Unity, 30 Unreal, 30 Godot and 60 small-engine releases and the first 120 others, with the same limits as before.
- Every zip is checked with the code that has the corrections above. The findings are shuffled with seed 20270113, and the first 100 are read, but no more than three from one release.
- Everything else is as above. The reports of 700 releases from place 16,001 on were made before, to compare 0.3.9 with 0.3.10. Only the one that changed was read.

### Results of the second round

27 December. There were 11 Unreal releases, and the other groups were full, the last at place 23,108. That made 251 releases, and all of them could be downloaded. 83 have a finding, 44 errors and 82 warnings in all. The 100 that were drawn are from 76 releases.

| | Errors | Warnings |
|---|---|---|
| drawn | 38 | 62 |
| right | 37 | 29 |
| harmless | 1 | 11 |
| open | 0 | 21 |
| wrong | 0 | 1 |

- One of 100 is wrong, so there is no third round. The true rate could still be up to 4.7% (one-sided 95% limit), and for errors, with none of 38, up to 7.6%.
- The wrong one is about a game made with Unreal Engine that has `UEPrereqSetup_x64.exe` and `vc_redist.x64.exe` next to each other. The small exe at the top names the second one and offers to run it. The report looked only at the first one and said that "no program there seems to run it". Now every installer in the package is looked at.
- Most of the harmless ones are plugins of Qt for things that the program does not do, tools that came along in a folder of Python or Node.js, and DLLs for a processor for which the package has no program.
- 7 of the 21 open ones are about a runtime older than the compiler. Six are about a DLL that the program that loads a plugin may bring.

The second script looked at 694 programs in the 251 releases. As before, every DLL that it finds missing at the start is in the report. The differences were five DLLs that Windows has and delvewheel does not list, the lines about the installers of Unreal games, the two templates of distutils, and functions that pefile did not see because it stops after 8,192 exported functions or 512 letters of a name.

All of this is in 0.3.11, with a failing test first. On the 208 zips of the first two samples and the 98 of this one that had a finding or an unread file, only the reports named here changed: the ones with cx_Freeze, with the Chinese names and with the two installers.

## Damaged files

27 December. The section "Hostile files" asks whether a file can crash the program. This one asks whether the report says that a package is fine although a file in it was cut off, overwritten with zeros or has a header that contradicts itself. README and PLAN.md had numbers only for DLLs that were emptied or cut in half.

### How it was tried

- Six real packages for which 0.3.11 finds no error: a C++ program with its own runtime, a published .NET 10 program, a program for .NET Framework, one with `VC_redist.x86.exe`, an NSIS installer and a program made with PyInstaller. In 15 of their files one thing was damaged at a time, 1,788 in all: cut at 17 places, zeros at the start, in the middle and at the end, each field of the header that Windows looks at, each table and each section, and the whole file replaced by nothing, zeros, a text or a web page.
- Two zips made from the first package, one packed and one only stored. They were cut, overwritten and changed in every field of the end record, of up to four entries in the list and of the headers of these files, 1,037 in all. 7-Zip and Info-ZIP's unzip looked at the same files.
- One exe or DLL was drawn at random from each of 400 new releases without an error, and damaged in seven ways.

Nothing crashed and nothing took longer than usual, neither with 0.3.11 nor with the new code.

| 400 releases, one file damaged | exit code 0 from 0.3.11 | from 0.3.12 |
|---|---|---|
| empty | 142 | 0 |
| only zeros | 142 | 0 |
| a web page | 142 | 29 |
| cut at any byte | 67 | 11 |
| cut at a multiple of 4,096 | 70 | 13 |
| only zeros from a multiple of 4,096 on | 396 | 26 |
| 64 KB of zeros somewhere | 391 | 333 |

Of the 1,788 changes in 15 files, 0.3.11 had exit code 0 for 1,177 and 0.3.12 has it for 361. Of the 1,037 changes in the two zips it was 454, and 244 now. 7-Zip and unzip both refuse 186 of the 454 and 34 of the 244.

What is left:

- A web page in place of a DLL. Some packages have texts with such a name, so that stays a line under "not checked". If a program needs the DLL at its start, it is an error as before.
- The 24 files that were cut and still get exit code 0 have everything that Windows loads. What is missing was looked up for each of them: it is a part of the signature or of the names for a debugger. A 25th was a program from an older PyInstaller, with another text in it than the newer ones have, and that is corrected. Programs from PyInstaller 3.6 cannot be told apart from cut ones.
- A hole in the middle of a program. Windows does not notice it either until the code there runs. See "A hole in the middle" below for what 0.3.13 finds.
- In the header: tables that are switched off, sections without their data, and processors that are not supported, which the report names under "not checked".
- In a zip: damage in files that are no programs, and changes that 7-Zip and unzip do not mind.

### What was changed

A test failed on the code of 0.3.11 first for each of these. CHANGELOG.md has the list. Some rules come from what real files look like, so they were counted on 16,830 programs and DLLs from 1,298 releases before they were written:

| Rule | Files that break it |
|---|---|
| the sections follow each other without a gap, and the size in memory has room for them | 0 |
| alignments are powers of two, the file is marked as executable, the format fits the processor | 0 |
| the table of relocations can be followed to its end | 0 |
| there is something else than zeros where the program starts | 0 |
| the signature lies inside the file | 11, in 5 releases |
| the checksum of a signed file is right | 7, in 7 releases |

The last two are only used for `vc_redist`, for Unreal's installer and for the runtime DLLs, which nobody changes. Others do change signed files and leave the old signature behind.

All 18 programs made with NSIS or Inno Setup in the first 1,300 releases have the size that they claim, and the 15 of NSIS have the right checksum. NSIS computes it from byte 512 on.

Then both versions ran on 2,514 releases, 14 of them zips from 287 to 711 MB. Six reports differ:

- One file is a program for Linux with the name of one for Windows. That was a line under "not checked" and is exit code 2 now, which is right.
- Four packages have files such as `._app.exe` that macOS adds, and these are no longer counted.
- One was a false alarm of the new code. The package brings PyInstaller itself, which has its start program four times without anything behind it. A test failed first, and these are left out now.

### On a real Windows

`tests/start/damaged.ps1` makes 51 cases out of the small programs of the job `start`: one field of the header changed, zeros in one place, a program that is cut off, and settings that end in the middle, are empty or have comments. It starts each of them on Windows Server 2022, on the PC of GitHub and not in the container, because these programs need no runtime.

- 39 do not start, and rscleanpc gives none of them exit code 0.
- 12 start. For 11 of them it finds nothing. The last one has only zeros in the table of relocations. Windows did not need that table here, but such a file is damaged all the same.

The first complete run showed two rules that were too strict. Windows loads a file that claims more memory than its sections need, and it loads a DLL that is marked for a later Windows than 10. No real file had either of them. Both rules are corrected, and the numbers above are from after that.

libFuzzer ran again with the final code, four minutes on the program reader and two on the zip reader: 1.3 and 3.8 million runs. 30,000 random packages went through the sanitizers as well. Nothing crashed, hung or read outside a file.

### Time and memory

The same 14 large zips, on two cores of a cloud machine, with the file already in memory:

| | 0.3.11 | 0.3.12 |
|---|---|---|
| all 14, 6.2 GB | 54.3 s | 38.9 s |
| the slowest, 666 MB with 72 programs and DLLs | 7.5 s | 5.3 s |
| the most memory, for a zip of 704 MB | 1,450 MB | 1,450 MB |

40% of the time went into looking for the names of installers at every byte of every program. That looks only at dots now. The rest is unpacking and checksums, which read eight bytes at once now. Memory is the zip and its largest program, as the README says.

### A hole in the middle: what would be good enough

Written on 27 December before anything was counted. 333 of the 400 folders with a hole of 64 KB still get exit code 0. In some of them the damaged file itself may prove it. Three checks are counted, each on its own:

- Authenticode: a signature contains a digest of the file. It is computed again and compared. Who signed, and whether Windows trusts that, does not matter here.
- The checksum in the PE header, for every file in which it is not 0.
- Lists of digests that the package brings itself, such as `RECORD` of Python packages, `SHA256SUMS` or the manifests of ClickOnce.

A check goes into the program only if all of this holds:

1. It finds a hole in at least 34 of the folders that are missed today, which is one in ten.
2. It reports no file in about 2,500 undamaged releases. A file that somebody changed after it was signed, and that still works, counts as a false alarm. The only exception is a file that is shown to be damaged in some other way.
3. The 14 large zips take at most a quarter more time than with 0.3.12, and the most memory stays the same.

If a check fails the second point and a narrower one is made out of what was seen, that one has to pass on at least 1,000 releases that were not looked at before. If none passes, no code is added.

### The count

One exe or DLL in each of 400 releases got a hole of 64 KB at a random multiple of 4,096, drawn like the 400 above. Some of the releases on GitHub have changed since, so it is not exactly the same draw: 338 folders are missed and not 333. "Undamaged" are 41,162 programs and DLLs in 2,500 releases.

| Check | Holes found, of 338 | Undamaged files that it reports |
|---|---|---|
| Authenticode digest | 23 | 2 files, in 2 releases |
| checksum in the header | 87 | 246 files, in 127 releases |
| lists that the package brings | 1 | 30 files, in 3 releases |

- 314 of the 338 files have no signature. Most signed files in a package are DLLs from Microsoft, and the programs that somebody publishes on GitHub are rarely signed. The two false alarms are both `Qt5Core.dll`, in which Qt's installer and `windeployqt` write another path. The 23 files all have a checksum too, which is wrong after the damage as well.
- The checksum is 0 in 229 of the 338. Many tools change a program and leave the old checksum, for example those that add an icon or a script.
- `RECORD` was the only list that named one of the 338 files.

So Authenticode and the lists miss the first point, and the checksum misses the second. No check goes in as it is.

### A narrower rule

A wrong checksum becomes evidence when there is a hole as well: the checksum is not 0 and wrong, and in the section where the program starts there are 4,096 zeros from a multiple of 4,096 in the file on. The rule finds 39 of the 338 and reports none of the 41,162 files, but it was made from them. It goes in only if it reports none in at least 1,000 releases that were published later and not looked at before.

A rule without the checksum would find more. 64 KB of zeros in that section, in a file whose checksum is 0 or wrong, are 130 of the 338. But undamaged files have up to 61,440 zeros there, so it would work for a hole of exactly this size and little else. It is left out.

### The narrower rule on new releases

The list comes from GH Archive, from 13 July to 23 August 2026, made like the one of the sample before. No repository of the 2,500 releases is in it. It was fetched in two parts, because the first three weeks had only 405 releases that could be downloaded. The seed is 20270117 for both, and the SHA-256 sums of the addresses begin with `7bbcddbc457a7a54` and `0ad33318401687c5`. 1,216 releases were downloaded.

| | made from | new |
|---|---|---|
| releases | 2,500 | 1,216 |
| programs and DLLs | 41,162 | 18,679 |
| with a wrong checksum | 246 | 127 |
| reported by the rule | 0 | 0 |
| folders with a hole, missed by 0.3.12 | 338 of 400 | 326 of 400 |
| found by the rule | 39 | 49 |

- 0.3.12 and 0.3.13 give the same report and exit code for all 3,716 releases.
- No case in 1,216 releases means a true rate of up to 0.25% (one-sided 95% limit).
- The 14 large zips take 39.1 s, and 40.5 s with 0.3.12 on the same day, which is no difference. The most memory is the same, 1,416 MB. The checksum is only computed when there is a hole.

All three points are met, so the rule is in 0.3.13. 299 of the 400 folders still get exit code 0. In most of them the file has no checksum, or the hole is in the data and not in the code. Zeros are normal in data: 53 undamaged files with a wrong checksum have 64 KB or more of them somewhere.

## A blind round for 0.3.13

### The rule

Written on 31 December, before any of these releases was downloaded.

- The question is how often 0.3.13 (commit 76d529bf of the branch `holes`) is wrong on releases that did not exist when its rules were written, and what it misses in them.
- The list comes from GH Archive, from 25 December to 30 December 2026, 21:59 UTC. Every earlier sample ends on 24 December or before, so no release was in one. An earlier release of the same project may have been. To make that rare, repositories are left out that are in Scoop's Main or Extras or in winget on 31 December, or that had a release with a zip from 1 June to 23 August, the months from which the last samples came.
- One zip for each repository, from its newest release, chosen and sorted as for the last samples, up to 300 MB. Shuffled by Python's `random` with seed 20270118. That gives 4,185 addresses, and the SHA-256 of the list, one address in each line, is `fcdda1856e9c8f18bd980adf2ad6b9c2ad0521a6db6e3de4bc03088223705ba0`.
- The first 150 that have an exe or a DLL are taken. A download that fails is counted and not replaced. If fewer than 100 can be analysed, the sample goes on until there are 100.
- Every zip is checked without any option. Nothing is started.
- An error is wrong if the DLL is not imported at the start, or is in the package where Windows finds it, or is part of Windows. A warning is wrong if what it says is not true of the files. "Could not be read" is wrong for a sound file. Each one is checked with pefile and the list of delvewheel, and where that does not settle it by reading the files.
- Missed is counted on its own: a DLL that a program needs at its start, that is not where Windows finds it and not part of Windows, and that the report does not name in an error or a warning. A second script that shares no code with rscleanpc looks for these in every program.

The limits:

| | too many |
|---|---|
| releases with a wrong error | more than 1 in 50 |
| releases with a wrong "could not be read" | more than 1 in 50 |
| releases with a missed DLL | more than 1 in 50 |
| releases with a wrong warning | more than 1 in 10 |

Every mistake gets a failing test before it is fixed, also when the limits are kept. A mistake that is fixed still counts for 0.3.13.

### Results

The first 286 addresses of the list were looked at. 24 no longer existed, 112 zips have no exe and no DLL, and the other 150 were all downloaded. Eleven of them had another size than in the list, so somebody had replaced them since. They were taken as they are now.

| | |
|---|---|
| releases | 150 |
| exit code 0, 1 and 2 | 107, 36 and 7 |
| releases with an error | 36 |
| releases with a wrong error | 0 |
| releases with a warning | 24 |
| releases with a wrong warning | 1 |
| releases with a wrong "could not be read" | 0 |
| releases with a missed DLL | 0 |

- All 36 errors are about a missing Visual C++ runtime. pefile finds each import, and none of the packages has the DLLs or their installer.
- The wrong warning is one of 32. A program for .NET Framework was said to lack two DLLs. It has them inside, in a zip that is a resource with the name `Bundle`, and loads them from there. The rule for such programs looked at the names of the resources and for a second program that is not compressed. It looks for a zip with an exe or a DLL in it now, under any name. A test showed the mistake first, and the reports for the other 149 releases stay the same.
- Seven times the exit code is 2. One zip uses LZMA, one is encrypted, and five have only .NET DLLs, for which the report says that there is nothing to check.
- The second script looked at 321 programs and found 149 cases where one lacks a DLL at its start. The report names all of them. It named 12 more that Windows 10 22H2 has and the list of delvewheel does not, such as `combase.dll`, `dcomp.dll` and `icuuc.dll`. It also said that functions were missing in DLLs of Qt and in one other, because pefile stops reading a long list of exports. A third reader found every one of them.
- That script does not look at what .NET programs refer to. Another one with dnfile did, for all programs in the 47 packages with .NET files. It found nothing that the report does not have.

All four limits are kept. No case in 150 releases means a true rate of up to 2.0% (one-sided 95% limit), so this says less than the 300 releases for 0.3.4 did.

### More warnings of the kind that was wrong

The wrong warning said that a .NET program lacks DLLs. After 0.3.13 was published, on 31 December, more warnings of that kind were looked for. 1,672 further releases with a program were checked, up to 40 MB each: the rest of the list above, and releases from June and July that no sample had reached. Together with the 1,200 releases that were still at hand, 9 of them have a warning about missing .NET DLLs.

- All nine are true. Four packages hold only a part of the program, as an update does. Four lack one or two DLLs. None of the eight has the DLLs inside or handles the event for a missing one. Three can download files, and it was not looked at whether they fetch these.
- The ninth is true and of no use. `*.vshost.exe` is a file that Visual Studio up to 2015 made for its debugger, and [Microsoft says](https://learn.microsoft.com/previous-versions/visualstudio/visual-studio-2015/ide/hosting-process-vshost-exe) not to start or ship it. It needs a DLL that only Visual Studio has. Such a file is now one line under "not checked", like the templates of setuptools, if it also refers to that DLL.

## What the tests do not notice

26 December. In the code that was new in 0.3.0, single conditions, signs and names were changed one at a time, 67 changes in all, and the tests were run on each. 40 were noticed. Tests were written for the others until only one was left that cannot make a difference: an error and a warning about the same folder are never about the same programs.

Two of the new tests failed on the code as it was:

- A DLL can pass a function on to another DLL (a forwarder in its export table), and that one to a third. The third was never looked at, so nothing was said when it was missing or lacked the function. Windows does not start such a program. It was tried in the container, see "Order of work". Windows adds `.dll` to the name of the next DLL only if there is no dot in it, and so does rscleanpc.
- When a function that was passed on was the only reason to load a DLL, the line "how:" said that the program loads that DLL itself.

None of the 930 releases above has a DLL that is missing in this way.

### The rest of the code

Later on 26 December a script did the same with all source files except `main.cpp`: every comparison, sign, number, `if`, `break`, `true` and `false`, and `and` for `or`. 3,997 of the changed programs could be built. In the three files that read programs, zip files and packed data there were 1,743, and the tests as they were did not notice 603 of them.

The new tests are in `test_pe.cpp`, `test_zip.cpp` and `test_check.cpp`, and three are files of their own:

- `test_dotnet.cpp` for the tables of .NET files, `.deps.json`, the .NET versions and programs in a single file.
- `test_package.cpp` for the names of installers inside programs, names with odd characters and what is read from a folder.
- `test_report.cpp`, which compares whole reports with `tests/reports.txt`. A change of any sentence shows up there.

After that 433 of the 3,997 were not noticed. I read them one by one. Most are limits for damaged files that are off by one, start values that are written over, reads one byte too far, which only the sanitizers can see, and conditions that end in the same report either way. A few need a disk that fails while it is read. The sanitizers and the tests with random files were not part of this count, because they take too long to run thousands of times.

Two mistakes in the code came out of it:

- Visual C++ 6 wrote full addresses into the table of the DLLs that are loaded later, and the reader knew that for the table, but not for the list of functions behind it. Such a program ended with "the functions imported from x.dll cannot all be read" and exit code 2. A test failed before it was fixed. The new reading was compared with pefile on the file that the test makes, not on a real program from that time.
- With more than one file for another processor, the report said "2 file for another processors". That was seen when `reports.txt` was read for the first time.

0.3.1 and the new code were also compared on 40,000 packages from `tests/fuzz_package.cpp`. Apart from the corrected line, and "drivers or boot programs" instead of "driver or boot programs", three reports differ, and only in the reasons for a damaged file that both name as not read.

The size of a row in the tables of a .NET file depends on how many rows other tables have. `test_dotnet.cpp` has these sizes from dnfile, a second program for such files. They were compared for 687 combinations. The two differ when one of two tables is large: ECMA-335 counts table 0x2B among those that attributes can belong to, and dnfile does not, and the first table never has more than one row, which rscleanpc relies on. dnfile also switches to the larger size one row later than ECMA-335 says.

### main.cpp

The last file, also on 26 December. Of 234 changed programs that could be built, the tests did not notice 134. They ran the finished program nine times and never looked at its exit code, which is what a build depends on. Only the Action in `test.yml` did, for one good and one bad release.

`tests/command.cmake` replaces those nine. It runs the program about 40 times on small releases, with every option and with wrong commands, and compares the exit code and both outputs. 25 changes are still not noticed. 17 are sentences of `--help`, which only have to be read by people. Four need a disk that fails while it is read, and two make no difference. The last two are about an argument that is not valid text. That exists only on Windows, and `windows.yml` tries it there.

One mistake came out of it, on Windows only. The test has a folder whose path is longer than 260 characters. Windows does not find such a path unless it starts with `\\?\`, so the check of the whole release ended with exit code 2 and "The system cannot find the path specified". The first run of the job `arm64` failed on that, and on nothing else in the test. Names with Japanese characters and an emoji worked. How many releases have such long paths was not counted. No earlier measurement could show it, because the releases were all checked on Linux.

Later the same day `--help` got a test too. `tests/help.txt` has the text, so a change of any sentence shows up there. The options in it are compared with those in `main.cpp`, the versions of Windows that it names have to work, and the default has to be the one that is used without `--windows`. After that 8 of the 234 changes are not noticed, the ones above without the sentences.

Since 0.3.5 the test also reads a file of Linux that claims to have 4,096 bytes and gives only a few. With that, the changes in the function that reads the zip file are noticed too, except for one that makes no difference.

The test on Linux compiles with `-O1` now. With `-O3` and the sanitizers that took 144 of the 205 seconds of the job.

### action.yml

The script in the action had only been run by workflows, with a few inputs. `tests/action.sh` takes it out of `action.yml` and runs it as GitHub does, with a stand-in for cmake that copies the finished program. It tries every input, several releases at once in each order of results, names with spaces, backslashes and brackets, a build that fails and what is different on Windows.

Then words, signs, numbers, quotes and whole lines were changed one at a time, 276 changes in all. 24 are not noticed. 8 are lines without which GitHub cannot load the action, so `test.yml` would fail. 16 make no difference, such as quotes around a number.

One mistake came out of it. `dist/app [x64] *.zip` found nothing, because the shell reads `[x64]` as one of three letters. The action said so and failed, so nothing went unnoticed. The README names only `*` as special, and now that is true.

### What changed in 0.3.4 to 0.3.6

Before the next measurement the lines that are different since 0.3.3 were read again and changed on purpose, with more kinds of changes than before: words taken out of sentences, names out of lists, conditions forced one way, and whole lines deleted. 728 of the changed programs could be built, and 13 were not noticed. For 6 of them there are tests now, and 7 make no difference. The new tests are about a single name that looked like a DLL of DirectX (`videodecoder40.dll`), "1 more are built with it", `directml.dll`, a package with .NET programs for two processors, and two versions of Windows that do not exist.

Of 7 changes in the one line of `action.yml` that is new, 3 were not noticed. A path with two pairs of `[ ]` is in the test now, and the third change makes no difference. All of these tests passed on the code as it was, so there was no mistake to correct.

The lines that are new in 0.3.7 went through the same: 599 changes, 34 of them not noticed at first. After more tests 8 are left, and none of them makes a difference. Of the conditions that are new in 0.3.8, 29 were changed by hand. Two changes showed a missing test, which is there now, and two showed code that was not needed. For 0.3.9 it was 18 changes by hand in the new conditions of `check.cpp`. 14 were not noticed at first, and all of them are now.

For 0.3.10 the script went over the new lines again, on 27 December: 325 changes, 29 of them not noticed. There are tests for these now, four changes are left, and none of the four can make a difference. Among the 29 was the condition that keeps the DLLs under "how:" out of "same for", which is older and had no test at all. Three conditions were not needed and are gone. One mistake came out of it: a DLL that needs the missing DLL only because it passes a function on to it was left out of "same for". None of the 163 packages with a finding has such a DLL. The lines that are new after that went through the same, with 150 changes. Three were not noticed at first.

For 0.3.12 it was 1,449 changes in the new lines of the readers, 1,380 of which could be built. 172 were not noticed at first. About a dozen of them showed something that no test tried, such as a program for DOS, a DLL that has the mark of a .NET program in it, a signature after the list of a zip, or UTF-16 with the bytes the other way round. There are tests for these now. Three conditions were not needed and are gone. Most of the others are about speed, about a byte more or less in places where that makes no difference, or about the order of bytes on processors that this was never built for.

For 0.3.13 it was 15 changes by hand in the new rule. Five were not noticed at first. One showed a condition that was not needed, two showed missing tests, and the last three make no difference in files that Windows starts. libFuzzer ran 1.3 million times on the program reader, with holes and wrong checksums among its first files. Nothing crashed.

`tests/documents.cmake` compares what the documents say with the program: the version in the README, `windows.yml` and `CHANGELOG.md`, the inputs of the action, and the three numbers of DLLs. The example at the top of the README has to be what the program prints. All of that was right on 26 December.

## The audits

What the program gets in each audit, from a script, in a program built with both sanitizers and with 20 seconds for each input, or 60 for the largest:

- zips: names that lead out of the folder (`../`, `C:\\`, `\\\\server`, `/etc/`), names with zeros, line breaks, escape sequences and 65,535 letters, the same name twice, a file and a folder with one name, 65,536 entries and zip64, entries that overlap, sizes that are not true, a small zip that unpacks to more than 4 GB, zips in zips 50 deep, a zip that contains itself, encrypted ones, every prefix of a small zip, and every byte of it changed;
- programs: every field of the headers with 0, 1, 0x7FFFFFFF and 0xFFFFFFFF, imports and exports that point to each other or to themselves, DLLs that need each other in a circle, a chain of 5,000 DLLs, every prefix, and random changes;
- packages made to keep it busy: a text such as `.exe` or `costura` millions of times, thousands of programs, DLLs, .NET files, settings or installers that all belong together, and small zips that need gigabytes of memory;
- folders: links in a circle, links that lead out, links to nothing, a pipe, a socket, a device, a folder that cannot be read, a file that cannot be read, a file that disappears, names that are not UTF-8, folders 300 deep;
- the command: no argument, unknown options, options without a value, empty and very long values, and output into a closed pipe or a full disk;
- the Action: paths and inputs with spaces, quotes, `$( )`, backticks, `;`, line breaks and names that begin with `-`.

Before and after each run the input is compared byte by byte, and so is the folder around it. The program has to end by itself with 0, 1 or 2, write no line that GitHub takes for a command and leave every file as it was.

`tests/audit.py` makes the zips, programs, folders and commands, and `tests/audit_action.sh` the inputs of the Action. `tests/unharmed.sh` compares every file of a project before and after. The packages that would keep the program busy are in `tests/test_hostile.cpp` and `tests/test_effort.cpp`. libFuzzer is built with `-DRSCLEANPC_FUZZ=ON`. The reports for real releases are compared before and after each correction. In the first audit these were the 150 releases of the blind round and 1,200 older ones.

### First audit, 31 December

It found mistakes, so it does not count. No input made the program crash, no sanitizer reported anything, and no file was changed.

| What | Before | Now |
|---|---|---|
| 500 names with 32,000 `./` each | more than 20 s | under 1 s |
| 1,500 folders with the same DLLs, needed later | more than 60 s | under 2 s |
| 3,000 folders, each with an installer of the runtime | 35 s | 1 s |
| 1,500 .NET programs and DLLs that all refer to each other | several minutes | stops after 4 s with exit code 2 |
| 200 MB of `.exe` in one program | 132 s | 3 s |
| a .NET program with a name of 60,000 letters that fits everywhere | 131 s | under 1 s |
| 1,500 programs that need the same 3,000 DLLs, each without another DLL | more than 60 s | 6 s |
| 3,000 programs and 50 DLLs that are in 1,000 other folders | 31 s | 12 s |
| 1,000 DLLs that are missing at the start and for 3,000 files later | 38 s | 7 s |
| a way of 1,500 DLLs, and one is missing on each step | more than 60 s | 4 s |
| a zip of 0.1 MB with ten programs that share one long name | 2.9 GB of memory | 1.2 GB |
| two links that lead to each other | exit code 2 for the whole folder | left out |
| a pipe instead of a file | waits forever | exit code 2 |
| the report does not fit on the disk | exit code 0 | 2 |
| a name with a line break in the Action | can give GitHub a command | printed behind `checking` |

The first script did not find most of these. They came from reading the code for searches inside of searches, so each audit has to read all of it too. The reports for the 1,350 real releases did not change by a single line. The jobs `start` and `arm64` passed with the code after the first corrections, and they are run once more with the last.

### Second audit, 31 December

It found mistakes too, so the count stays at zero. The scripts found none: 5,029 inputs for `tests/audit.py` with the seed 101, 253 for the Action, and all tests with the sanitizers passed. Every mistake came from reading the code again, and all of them are packages that keep the program busy or fill the memory. Some repeat one thing where the first audit had only looked at different ones, such as the same file name thousands of times in one zip.

Measured with a normal build on a machine with two processors that had other work at the same time:

| What | Before | Now |
|---|---|---|
| 200 MB in one program that name the same installer again and again, after 998 others | 32 s | 4 s |
| 600 programs of 0.2 MB with 8,000 DLLs each, whose functions share one text that does not end | 0.8 s for each | 8 s for all, the rest counts as not read |
| 600 .NET programs of 0.8 MB with 60,000 files inside that share one long name | 0.2 s for each | 4 s for all, the rest counts as not read |
| a `.deps.json` of 1 MB with a very long name of a file or target | more than 60 s | under 1 s |
| 5,000 programs with the same name that share settings of 16 MB | more than 60 s | stops after 12 s |
| a DLL with a manifest that names 16,000 folders, and 3,000 programs | 1.6 GB of memory | 10 MB |
| 30,000 installers of the runtime and 30,000 programs that lack it | more than 30 s | 7 s |
| 1,000 .NET programs that share a name, each with 3,000 DLLs packed inside | more than 30 s | stops after 5 s |
| 20,000 programs, and each has its own copy of a .NET DLL | 15 s | stops after 2 s |
| 20 .NET programs with one name that refer to 5,800 missing DLLs each | 27 s | under 1 s |
| 4,000 missing DLLs, each for the same 500 programs and one more | more than 30 s | 3 s |
| 200 programs that need functions with names of 60,000 letters | 15 s | stops after 6 s |
| 60 problems in each of 60,000 programs with long names | more than 7 GB of memory | 1.3 GB |
| 1,000 files named `vc_redist.x64.exe` that say they use 960,000 functions each | 16 s | under 1 s |
| 1,000 installers in folders with long names, and 1,000 programs that name 999 others each | more than 60 s | stops after 4 s |
| 1,000 links to one DLL of 20 MB | reads it 1,000 times | reads it 28 times, the rest counts as not read |

The last three, and names of functions with 60,000 letters that the report repeated in full, only turned up when the corrected code was read once more. Such a name is cut after 1,000 letters now, and a function that is passed on to a DLL with a name of more than 260 letters counts as damaged.

Two limits are new. What the reader does beyond the size of a file is counted for the whole package, and a file in a zip that unpacks to more than twenty times its packed size counts there as well. When that is used up, the remaining programs count as not read. The other limit, for following DLLs, now also counts long names, settings that are read again and what the report has to remember.

641 zips from Scoop's lists, up to 150 MB each, were downloaded on 31 December and only read. Their reports before and after all corrections are the same, and so are the exit codes. Of the first limit they used less than one part in a hundred, and none of them reached the second one when it was a hundred times lower. Zips over 150 MB were not tried again.

### Third audit, 31 December

It found mistakes as well, all by reading, so the count stays at zero. Measured with a normal build, on a machine with two processors:

| What | Before | Now |
|---|---|---|
| a file of 10 MB in a zip that has only empty blocks of deflate | 20 s, and that twice | under 1 s for 100 MB |
| a program of 1 MB whose sections all show the same part of it, with a table of 512 MB there | 1.2 s, and up to 4 GB are possible | counts as damaged |
| a `.deps.json` of 16 MB with millions of texts below one long name | 9 s for each | under 1 s |
| 1,500 folders with names of 60,000 letters, each with a program and a DLL | more than 90 s | stops after 4 s |
| 3,000 programs that need a DLL which lies in 3,000 folders with names of 6,000 letters | 57 s | stops after 13 s |
| 1,000 installers of the runtime, and 100 programs that name another one and import 8,000 DLLs | 3.5 s, and it grows with the programs | 3 s for 3,000 programs |
| 8,000 DLLs that are missing at the start, and for 20 files later | 6 s, and it grows with the files | 7 s for 500 files |
| one function with a name of 60,000 letters, passed on and imported 20,000 times | 1.1 GB of memory | under 0.1 GB |
| a name with `\r` in the Action | GitHub ends a line there as well, so the rest can be a command | printed as `?` |

The last one is from the source of GitHub's runner, which reads lines with `ReadLine`, and was not tried on GitHub. `tests/audit_action.sh` only looked for `\n` and now looks for both.

Three audits in a row found packages that keep the program busy, so it now has a last resort as well: it stops itself with exit code 2 after ten minutes of processor time. That was tried on Linux with two seconds instead. The part for Windows was only compiled so far. What still grows with the size of a zip are blocks of deflate that have their own codes and no content: 100 MB of them take 26 s.

374 zips from Scoop's lists, up to 40 MB each, were downloaded and only read. Their reports and exit codes before and after are the same. They used at most 0.11 % of the first limit, and none reaches the second one when it is a hundred times lower.

### Fourth audit, 31 December

Reading found four more, so the count is still zero:

| What | Before | Now |
|---|---|---|
| built with `-D_GLIBCXX_ASSERTIONS`, a repeat that begins where the output is already full | aborts on nearly every zip | works, and the tests with the sanitizers are built like that now |
| .NET files with paths of 60,000 letters that refer to 120,000 missing DLLs | more than 7 GB of memory | keeps the path once |
| 760 programs with a path of 6,000 letters that load the same 760 DLLs, each with an old runtime of its own | more than 7 GB of memory | stops after 3 s with exit code 2 |
| 250 programs with 8,000 functions each that are missing | 4.7 GB of memory, and a report of 640 MB | stops after 1 s, 1.2 GB |

The published programs were never built with that option. It only checks places in memory that nothing is read from or written to here.

`tests/audit.py` with the seed 505 had found nothing in the code after the third audit. The reports of the 374 zips are still the same after these corrections, and none of them reaches the second limit when it is a hundred times lower.

### Fifth audit, 31 December

Reading found five more, so the count is still zero:

| What | Before | Now |
|---|---|---|
| the action builds the program in the folder of the project that uses it, where a file named `cmake` stops the build | exit code 2 | builds in a folder of its own, out with 0.3.14 |
| 100,000 copies of a DLL for another processor in one folder, and 20 programs that ask for it 8,000 times each | 63 s, and it grows with the programs | stops after 1 s |
| 100,000 ways to one DLL that passes functions on to missing ones | 64 s | 1 s |
| a DLL in a folder with a name of 60,000 letters that lacks 8,000 parts of the runtime, which another program lacks as well | 3.3 GB of memory for each such DLL, and a report of 900 MB | stops, 0.5 GB |
| 2,000 functions that are missing for one program in such a folder | 2.8 GB of memory | stops, 0.8 GB |

370 zips from Scoop's lists, up to 40 MB each, were downloaded and only read. Their reports and exit codes before and after are the same, and none of them reaches the limit when it is a hundred times lower.

### Sixth audit, 31 December

Reading found three more, so the count is still zero:

| What | Before | Now |
|---|---|---|
| 500 programs that load a DLL which asks 8,000 times for the runtime, and its installer lies in a folder with a name of 60,000 letters | 42 s, and it grows with the programs | stops after 2 s |
| the same with a program that runs the installer | 29 s | stops after 1 s |
| 900,000 installers and 260 versions of the runtime | the search did not count what it does | stops after half a minute |

A fourth one was smaller: when an exported function named `later` was missing for a program and for a plugin, the report had an error and a warning about it instead of one error.

A new script made 1,500 packages with random numbers of folders, long names, installers, DLLs that pass functions on, manifests and .NET files, and looked for one that takes much longer than the steps that were counted. It found none after the correction.

`tests/unharmed.sh` is new. It runs the program and the script of the action in a small project and compares every file with its content, rights and time before and after: the project with its `.git`, the home folder, the temporary folder and a folder that a link leads to. It does that for a project that cannot be written too, and after the action was stopped halfway with three signals, and looks for processes that are left. The project has files named `cmake`, `cc`, `git`, `bash` and so on, and none of them was started. strace shows that the program starts nothing, writes no file and makes no connection. The action starts CMake, the compiler and its tools, `mkdir` and `uname`, and connects to nothing. A step in the job `start` does the same with the exe on Windows, from a path with spaces and next to files with the names of DLLs of Windows. It found no change in the project, and none of those files was used.

## Versions 1 to 3

Decided on 31 December. Corrections, audits and changes to the documents get a small number. 1.0.0, 2.0.0 and 3.0.0 come one after the other, and each has one large feature that somebody who uses the program notices. What the features are and why is written here before the code.

A version with a large feature is published when all of this holds:

1. The feature is finished and was measured on real releases.
2. All tests pass with the address and undefined behaviour sanitizers, and on every system that is supported: Linux, Windows and Windows for arm64.
3. `tests/unharmed.sh` finds no change.
4. The package was tried in an empty folder with the commands of the README, and the Action in a public repository that is not this one.
5. No pull request and no draft is open, and README, CHANGELOG and the limits are up to date.

This was changed on 1 January 2027. Until then two complete audits in a row had to find nothing. None of the first fourteen came out clean, so the rule would have kept back a feature that works. Three things still stop a release: harm to somebody's files or PC, a security hole, and a wrong result of the main feature. Everything else went into a list for 3.1, and the long audits came after 3.0.0.

If there is no time left for one of them by 7 January, it is not published, and this section says how far it got.

### 1.0.0: which Windows does it start on?

"The procedure entry point GetDpiForSystem could not be located in the dynamic link library" is the second message of this kind that users get and developers do not. The DLL belongs to Windows, but the function in it is newer than the Windows of the user. Until now the program only knows which DLLs Windows has, and the README names this as a limit. People ask about it for `GetDpiForSystem`, `SetThreadDescription` and `DiscardVirtualMemory`, some of them because of a finished DLL that a program brings along.

1.0.0 checks every function that is imported from a DLL of Windows against `--windows`, and says for each release what the oldest Windows is on which everything that is loaded at start is there. That number is what an author has to write into a README, and so far it has to be found out by trying.

The data comes from Microsoft's own container images for 1607, 1803, 1809, 1903, 1909, 2004, 20H2, and Server 2022 and 2025. The exports of the DLLs in System32 and SysWOW64 are read from there, nothing is run. For a Windows without an image nothing is claimed that its neighbours do not both show. The images for 1607 and 1803 are Server Core, which lacks some DLLs of a desktop, so a function is only called missing when the image has the DLL.

It is measured on releases whose authors name the oldest Windows, and every finding is read. If more than 1 in 100 releases gets a wrong one, it is not published.

What the images showed, and how the list deals with it:

- The first layer is what an installation has only for the images that are no longer made: 1803, 1903, 1909, 2004 and 20H2. The ones for 1607, 1809, Server 2022 and Server 2025 are still updated. Their `kernel32.dll` has `GetTempPath2W`, which the others lack. So a function that an updated older image has and a later one lacks counts as not known there. It can still be missing on a PC without updates, and the report says "with its updates".
- The documents of Microsoft are not enough. `SetThreadDescription` is said to be there since 1607, but in 1607 only `kernelbase.dll` has it, and programs import it from `kernel32.dll`. There it is in the image of 1803.
- ICU has its version in the names of its functions, so `icuin.dll` and `icuuc.dll` change with every Windows. They are left out.
- A function can also be too old. `--windows` means this Windows and every later one, so one that is gone from a later version gets the warning as well.
- API sets need a list of their own, because the DLL behind them is not named in the program. The images have a map of them in `apisetschema.dll`. The image of 1803 has the same 692 names as the list that was used before, which came from another project. The new list has 867.
- The API sets that begin with `ext-` can be missing by design, so nothing is said about them.

`src/windows_functions.inc` has only the names that some images have and others lack, in the DLLs with an import library in mingw-w64, the DLLs behind an API set and 26 more with documented functions. That is 4,527 of about 14,000.

A comparison with the documents: `Windows.Win32.winmd` (from the crate windows-bindgen 0.58.0) says for 11,001 functions since when they exist. The list disagrees with it for eight. The documents say 8.1 to 1607, and the image of 1607 lacks all eight. For one of them the image of 1803 does too. No function is there earlier than the document says.

Measured on 31 December with 534 zips: the list is made from every manifest in Scoop's Main (commit fd438606) and Extras (commit 4864fd0) whose only download is a zip of a GitHub release, 1,608 in all, one for each repository, shuffled by Python's `random` with seed 20270107. The first 560 were taken, 26 could not be downloaded or are over 200 MB. The SHA-256 of the list is `5c56bbccb60442934d743a565fd495c5830bc80b0c21c1114b936469103b76fe`. 513 have something to check.

- With the default, Windows 10 22H2, one release gets a new warning. It asks for `TryCreatePackageDependency`, and its README says that it does not run on Windows 10.
- For 36 releases the line about the oldest Windows names something newer than 1607. All were read. Three of these authors name a version, and none of them an older one than the report. One is diskspd, which says 1803, the same as the report.
- With `--windows` 1607, 1803, 2004 and 11-24H2 there were warnings about 40, 10, 1 and 0 DLLs, counted once for each release. A second program, which uses pefile and the exports themselves and not the lists, found the same functions. What it found and rscleanpc did not were nine releases in which only a plugin lacks the function. For Qt's `qwindows.dll` that was a mistake, because no window opens without it, so it now counts as part of the start, and with 1607 there are 51 warnings.
- No warning was wrong. For 513 releases that means a true rate of up to 0.6% (one-sided 95% limit).
- All other lines are the same as in the reports of 0.3.15, and no exit code changed.

What was not tried: no program was started on a Windows 10. `windows.yml` starts three small programs on Server 2022, one with a function that is there, one with a function that came later and one with an API set that came later.

The seventh audit read all of the source and found three mistakes, all of them in the new code: a DLL that asks for the same function 100,000 times took 40 s instead of half a minute, the line about the oldest Windows was printed for a package that has no program with such an ending, and the plugin of Qt could be taken from the folder of another program. All have a test that failed first. With the corrected code all 19 tests passed with the sanitizers, and `tests/audit.py` (seed 1010, 5,031 inputs), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, and libFuzzer ran nine minutes on each reader. Because of the three mistakes the count of clean audits is zero.

The job `start` found two mistakes in the workflow itself. When the container did not run, every program counted as started, and that is an error now. It also looked for names such as `CreateProcess` in the whole program, where the new list has them, and now looks at what the program imports. In the container the program with the function of 1809 started, and the two that need Server 2025 did not. After that the whole job passed (run 95).

The eighth audit read all of the source as well, compared the two lists with each other, and found four more mistakes in the new code. Each has a test that failed first:

- When only some of the supported versions of Windows have a DLL, its functions were not looked at. For a program that takes `WebAuthNCancelCurrentOperation` from `webauthn.dll`, the line said 1809 with `--windows 1607` and 1903 without it. 1903 is right. The lists have 656 such functions, counted for x64 and x86.
- The same for an API set. When the oldest supported Windows does not have it, the functions behind it were not looked at.
- When x64 and x86 have the same function since different versions, two programs could share one warning, and the version in it was right for only one of them.
- The line about the oldest Windows was printed when a file could not be read, although nothing is known about what that file needs. It is left out now.

`tests/test_oldest.cpp` found the second one. It makes random programs that import from the DLLs of Windows, and compares the oldest Windows and whether there is a warning with a plain calculation that puts all states next to each other. Its 20,000 programs agree now, and so did 1.9 million more with another seed, each checked for two versions of Windows.

The 534 zips from above were checked again before and after these corrections, with `--windows` 22H2, 1607, 1803, 2004 and 11-24H2. Three packages with a file that cannot be read lost the line, and in five the warnings are in another order. The correction for API sets then gave one release two warnings for one problem, because the set and the function in it came with the same Windows. That has a test as well, and with the last code the reports for 22H2 and 1607 have no other differences.

`tests/unharmed.sh` now also runs the action in a project that cannot be written, as a user without rights. The job `start` turns on the log of Windows for network connections, prints every program that connects while the action runs, and fails if rscleanpc is one of them. Run 96 passed with commit dd5455d. rscleanpc made no connection. MSBuild and `vctip.exe`, which belong to Visual Studio, each made one to port 443 while the action built the program. The others were GitHub's own services on that PC and the `curl` that tests the log. The job `arm64` passed with the same commit (run 97). Both passed again with the last code, commit 892ebf1 (runs 98 and 99).

With the last code all 20 tests passed with the sanitizers. `tests/audit.py` (seed 1414, 5,031 inputs), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, and libFuzzer ran nine minutes on each reader.

The ninth audit read all of the source, `action.yml`, the scripts and the workflows, but not the unit tests. It found two more mistakes, and each has a test that failed first:

- With `--skip` for a file that could not be read, the line about the oldest Windows came back even when a program needs that file at start, or when the plugin of a Qt program is that file. Now it only comes back when no program needs the file.
- "It is gone from Windows, or only in versions that are older than the ones you support" was printed when nothing is known about the later versions, and also for a function that x86 never had. The report now says since which version no Windows is known to have it, which is true in all of these cases.

60,000 random packages with damaged and skipped files were compared with a plain calculation of what a program reaches, and the line was there in the same ones. With the corrected code all 20 tests passed with the sanitizers in an empty folder. `tests/audit.py` (seed 1515, 5,031 inputs), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, and libFuzzer ran nine minutes on each reader. The jobs `start` (run 102) and `arm64` (run 103) passed with commit 17f5a88. Runs 100 and 101 failed because the new tests had not been uploaded yet. The 534 zips were not checked again. The correction came after the reading, so the count of clean audits is zero.

The tenth audit read the source, `action.yml`, the scripts and the workflows, and of the unit tests only a part. It found two more mistakes about the line with the oldest Windows, and each has a test that failed first:

- It came back with `--skip` when the plugin of a Qt program needs the file that could not be read. The ninth audit had only looked at the program and at the plugin itself.
- It was printed when the check stopped at the .NET files of a package that takes too long. The exit code was 2 all the same.

One case stays as it is. When the package has a file with the name of an API set that Windows knows, Windows uses its own, but the functions behind that set are not looked at. Packages with the C runtime of Windows 10 have such files.

With the corrected code all 20 tests passed with the sanitizers in an empty folder. `tests/audit.py` (seed 1616, 5,031 inputs), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, and libFuzzer ran nine minutes on each reader. The jobs `start` (run 104) and `arm64` (run 105) passed with commit 7caf19b. The 534 zips were not checked again. The count of clean audits is zero.

The eleventh audit read the source, `action.yml`, the scripts and the workflows, and a part of the unit tests. It found two more mistakes about the plugin of a Qt program, and each has a test that failed first:

- When a program imports from `qwindows.dll` itself, and from `Qt6Gui.dll` before it, a DLL that the plugin lacks was only a warning, and the exit code was 0. In the other order it was an error. No real program is known that does this.
- What the DLLs of the plugin need was not looked at, only the plugin itself. When such a DLL needs `CreatePseudoConsole`, the line about the oldest Windows said 1607.

With the corrected code all 20 tests passed with the sanitizers in an empty folder. `tests/audit.py` (seed 1717, 5,031 inputs), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, and libFuzzer ran nine minutes on each reader. The lists were read by a script. The jobs `start` (run 108) and `arm64` (run 107) passed with commit e689db9. Run 106 failed because Docker was not running on that PC of GitHub. The 534 zips were not checked again. The count of clean audits is zero.

The twelfth audit read the source, `action.yml`, the scripts and the workflows, and `test_pe`, `test_zip`, `test_package`, `test_dotnet` and the first 868 lines of `test_check` for the first time. It found two more mistakes about the plugin of a Qt program. Both made the line about the oldest Windows say 1607 where the program needs a newer one, and each has a test that failed first:

- When a DLL of Windows also lies in some other folder of the package, where the plugin does not look, what the plugin needs from it was left out.
- When the plugin calls a function that a packaged DLL passes on to a DLL of Windows, that function was not looked at. The same for a DLL that could not be read.

The plugin now goes the same way as everything else that is loaded at start. To check that, 195,000 random packages were compared with the same ones whose program imports from the plugin itself. The old code gave another line in 609 of 20,000, and the new code in none.

With the corrected code all 20 tests passed with the sanitizers in an empty folder. `tests/audit.py` (seed 1818, 5,031 inputs), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, and libFuzzer ran nine minutes on each reader. `fuzz_package` ran 60,000 rounds with seed 1818. The jobs `start` (run 109) and `arm64` (run 110) passed with commit 5916be6.

The files of the 534 zips were gone, and their order could not be made again. So 560 were taken from the same list of 1,608 in another order. 534 of them could be read, which is a coincidence, and 22 have `qwindows.dll`. With `--windows` 22H2, 1607, 1803, 2004 and 11-24H2 the reports before and after the correction are the same for all. 23 need something newer than 1607. These lines were not read one by one.

One case stays as it is. A DLL that only versions older than the supported ones had is an error, and the line about the oldest Windows does not count it.

The thirteenth audit read the source, `action.yml` and the workflows, and for the first time the parts of `test_check`, `test_effort` and `test_hostile` that nobody had read. Three kinds of random packages were compared in two ways as well, and those found two of the three mistakes. Each has a test that failed first:

- What a DLL of the debug runtime needs itself was not looked at when it is in the package. When `vcruntime140d.dll` is there and `ucrtbased.dll` is not, a program that imports only the first one had a warning and exit code 0. A real debug build imports both, and then there was an error already. In 60,000 random packages a plain loader disagreed 756 times, and in 100,000 with the new code never.
- The same files could give another report in a folder than in a zip. A program with the name `vc_redist.x64.msi` counted as an installer in a folder, one with the name of an archive was listed as an archive, and files of one byte were read in another way. That was so for 1,511 of 4,000 random packages, 60 of them with another exit code, and for none of 6,000 now.
- When a program needs an API set that is not in the list, the line about the oldest Windows said 1607 all the same. It is left out now, and the set is named under "not checked" as before.

The oldest Windows was also compared for 200,000 random packages with one program that imports everything itself. Six differ. Three of them were read, and all three are the DLL case that the twelfth audit left as it is.

With the corrected code all 20 tests passed with the sanitizers. `tests/audit.py` (seed 1919), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, and `fuzz_package` ran 60,000 rounds with seed 1919. The three lists are sorted and have no impossible values. The jobs `start` (run 111) and `arm64` (run 112) passed with commit fc217da.

libFuzzer ran nine minutes on each reader and found nothing, but without files to start from it hardly gets past the headers: it reached 81 places in the reader of programs and 382 in that of zips. With 140 small programs and 107 zips to start from it reached more than 1,200 and 5,500, and nine more minutes on each found nothing either. The next audits start with such files.

Not read in this round: `tools`, `tests/start/advice.ps1` and `damaged.ps1`, `command.cmake`, `action.sh`, most of `audit.py`, the second half of `reports.txt`, and the unit tests that the twelfth audit had read. The real releases were not checked again.

The fourteenth audit read the source, `action.yml`, the workflows, `tools`, the scripts and `audit.py`, but not all of the unit tests. It compared random packages in ways that had not been tried: with `--allow` for one DLL, each program alone with `--skip` for the others, one damaged file, one more folder around everything, and names in capitals. That found four of the five mistakes, and each has a test that failed first:

- `--allow` for a DLL that is in the package also hid what that copy needs itself. When `own.dll` needs `vcruntime140.dll`, `--allow own.dll` turned the error into a warning, and the exit code was 0. The line about the oldest Windows left it out as well.
- With `--skip` for one .NET program, another one in its own folder that lacks a part of .NET came out clean, because the DLLs of the first one counted for both.
- The same happened when that DLL of the first program was damaged, and in another case the second program got an error that was not true.
- A damaged `.scr` or `.com` did not count as a program, so a DLL next to it was an error for other programs and not a warning.
- `--skip` said "no such file" for an archive or a 16-bit program that the report names.

In 160,000 random packages with the new code, such a change still altered an error in 11, each time after damage to the exe of a .NET program or to an installer of the runtime, see 3.1.0 below. For 133 releases from Scoop's lists the reports before and after are the same, with 22H2 and with 1607.

With the corrected code all 20 tests passed with the sanitizers, and `tests/audit_action.sh` and `tests/unharmed.sh` found nothing.

### 3.1.0: corrections only

Decided on 1 January 2027: what is known to be wrong is corrected in one release, no feature is added, and the project ends there. 3.2.0 only comes if one more audit finds mistakes.

There were no open issues. The source was read from beginning to end, for 2.0.0 and 3.0.0 for the second time. Ten mistakes are corrected, and each has a test that failed before. Six come from the list for 3.1:

- When the exe of a .NET program is damaged, its folder still counts as that of a .NET program if its settings are there.
- A DLL in the top folder that imports from itself is listed under "same for".
- When the package has a file with the name of an API set that Windows knows, the functions behind that set are looked at. A Windows that does not know the set takes the file.
- A DLL that only versions older than the supported ones had counts for the line about the oldest Windows. `test_oldest` compares that line for 20,000 random programs with a plain calculation, now also when there is such an error.
- A program is no longer damaged because its header names a wrong place for the table of relocations. The one among the 119 installers names the place where the table was before its icons were changed. `damaged.ps1` has such a program, and Windows starts it. The first version of this correction also accepted an address where no section is, which Windows refuses, and `damaged.ps1` noticed that. A table that begins with a section still has to be right, and so does one that goes wrong after its first block, and any in a DLL.
- `--since` says when a .NET program that ran on every processor becomes one for x64.

Four were found while reading:

- `--since` repeated all DLLs of a finding when only one was new or gone.
- It also counted programs that are left out with `--skip`, and named only one of the processors that are left.
- Files of an `.msi` that its table MsiAssembly puts into WinSxS counted as lying in the folder that the table Directory names, so a program for Visual C++ 2008 could get an error. The same for `System32` below `WindowsFolder`.
- Settings in UTF-16 or with a byte order mark passed the test for completeness, and then nothing was found in them.

Measured with 298 zips and 106 `.msi` files from Scoop's lists (the commits named above, files of up to 130 MB), with `--windows` 22H2, 1607 and 11-24H2. The reports of 3.0.0 and of this version are the same for 401. The other three are programs made with a browser engine inside, whose icons were changed and whose header names a wrong place for the relocations. 3.0.0 said that they were damaged and ended with 2, and now they are read and have no error. None of the 106 installers has a DLL that goes into WinSxS, and that case was only tried with an installer made by `test_msi`.

All tests passed with the sanitizers. `tests/audit.py` (seed 3131, 5,031 inputs), `tests/audit_action.sh` (261 runs) and `tests/unharmed.sh` found nothing, `fuzz_package` ran 40,000 rounds with seed 3131, and libFuzzer ran five minutes on the reader of installers.

What stays as it is, because it would be a feature or cannot be decided from the files. The README lists the ones that matter to a user:

- `setup.exe` files made with NSIS and Inno Setup, and `.7z`.
- `--since` does not look at DLLs that are only needed later, and does not find a program again that was renamed.
- For an `.msi`: files in a `.cab` next to it, what it adds to PATH, conditions of components, and what it copies after the installation.
- Programs that are started by a launcher made with jpackage may find the DLLs in its `runtime/bin`, because the launcher changes where Windows looks. Not tried.
- A damaged `vc_redist` does not count as an installer, so a missing runtime is an error then. That is meant to be so.
- Nobody has read all of the unit tests and `reports.txt` in one round.

### 2.0.0: look into installers

Many authors publish a `setup.exe` or an `.msi` and no zip. For those the report says today that the content was not read, and it has nothing else to say. With 2.0.0 the finished installer itself can be given to the program, and what it would install is checked like a zip.

Why this one: of 4,242 manifests in Scoop's Main and Extras (the two commits named above), the first download is a zip for 2,346. It is an exe for 1,119, and Scoop unpacks 410 of these like an archive, as with NSIS, and 143 as Inno Setup. 172 are an `.msi` and 164 a `.7z`. No other limit in the README concerns as many releases.

Order of work: `.msi` first, because its format is documented by Microsoft and most of them pack their files with the deflate that is here already. Then `.7z` and NSIS, which need LZMA. Inno Setup is last, because its format changes with every version. Nothing is run or written to disk, as with a zip. Everything new reads hostile input, so each reader gets a libFuzzer program before it is used. What it cannot open has to stay a line in the report with exit code 2, and never a clean result.

It is measured on at least 100 real installers. If fewer than nine in ten of a kind can be read, that kind stays out and the README says so.

`src/cab.cpp` unpacks cabinets with MSZIP and LZX, and `src/msi.cpp` reads the tables of an `.msi` and gives its files the paths that the installer would.

Measured on 1 January 2027 with 119 installers of 93 projects. They are all `.msi` files of GitHub releases in Scoop's lists (the commits named above, every processor), 126 in all, without seven that are over 400 MB.

- All 119 could be read, which is more than the nine in ten that were asked for. Their 129 cabinets have 98,084 files, and each has the same content as with cabextract. The paths are the same as with msiextract, except for the names of the folders of Windows.
- 26 end with exit code 1. In 21 the Visual C++ runtime is missing. In five a DLL lies in another folder. All 26 reports were read. None of these installers has the missing DLL in its table File, a `vc_redist` in Binary or an action that starts one.
- One ends with 2. The header of one program says that its relocation table is where the icons are. Whether Windows starts it was not tried.
- None was installed, and no program was started.

What the tests and this reading found in the first version, and what was changed:

- The checksums in a cabinet were not looked at, so damage in a file could go unnoticed.
- Two folders of Windows with the same name in the table Directory counted as one. They have their own names now.
- A folder below System32 counted like System32.
- An installer that names the same cabinet for 20,000 disks, or has the same long text in every row, could use up time and memory. Both have a limit now.

`tests/test_msi.cpp` makes its own installers and cabinets. `tests/fuzz_msi.cpp` changes them at random 30,000 times, and libFuzzer ran nine minutes with them (4.2 million inputs) and found nothing. `tests/audit.py` (seed 2121, 5,031 inputs) and `tests/unharmed.sh` found nothing either. `tests/unharmed.sh` has an `.msi` now as well. 1,000 damaged copies of small real installers made no crash and no hang with the sanitizers.

`.7z` and NSIS, which need LZMA, and Inno Setup were not built.

### 3.0.0: what does this release need that the last one did not?

A release breaks for users when something has changed: a new compiler asks for a newer runtime, a library now calls a function of a newer Windows, a DLL got lost while packing. 3.0.0 takes the last release as well and lists what is different for users: the oldest Windows, installed runtimes, DLLs that were there before, processors.

Why this one: it answers a question that no report about a single release can answer, and it builds on the oldest Windows of 1.0.0. It says nothing about files that have only changed.

It is measured on at least 100 pairs of releases that followed each other. If nearly all of them have either nothing to say or only noise, it is not built.

Measured on 1 January 2027. The pairs come from the history of Scoop's Main and Extras since July 2026: for each manifest the last change of its version, when both downloads are one zip or `.msi` of a GitHub release. That gives 1,063 projects, shuffled by Python's `random` with seed 30. Of the first 560, 482 pairs could be downloaded and have at most 120 MB for each release, and 10 of these have no Windows programs.

- 451 of the other 472 have no difference, and 21 have one. In 14 something got worse for some users: a newer Windows is needed (6), a runtime or a DLL is missing that was not missing before (4), another .NET (2), no program for x86 any more (3), a runtime that is older than the compiler (1). Some have two of these.
- All 21 were read. One line was noise: a library had got a new number in its name. That is now the same library, and there is a test for it.
- In one of the 14 the new line is a DLL that a .NET library refers to, and the program may never need it.

The condition above was written before the measurement, and 451 of 472 is nearly all. By the letter it would not be built. It is built all the same, because the lines that do come are right and no report about a single release has them: 3% of these releases got worse for some users, and a check in a workflow runs on every one of them. What the condition was meant to prevent is noise, and there is hardly any.

`src/compare.cpp` compares the findings by what they are about and not by the paths, because the top folder often has the version in its name. What is not compared: DLLs that are only needed later, the .NET files that are not checked, and programs that were renamed. No program was started.

`fuzz_package` now compares each random package with itself and with the one before it, in both directions. 20,000 rounds with seed 30 found nothing. The jobs `start` and `arm64` passed for 2.0.0 with commit 8936889 (runs 118 and 119). Run 116 had failed, because Visual C++ did not compile a search that the other compilers take.

3.0.0 was published on 1 January 2027. The jobs `start` and `arm64` passed before (runs 121 and 122), and `readme` ran the published action (run 123). The action was also tried in [a public repository of its own](https://github.com/Revengesuzuki/rsCleanPC-example), on a Windows runner with Visual C++: the program with the runtime linked in passes and is compared with an earlier release, and the same program with the default of Visual C++ is an error. Before that it had only run in this repository.

The code of 2.0.0 and 3.0.0 was read a second time for 3.1.0.

The native DLLs that .NET files call were the other candidate. They were measured for 0.1.5 on two samples, and every hit was noise, so they are no feature on their own.

### 0.3.15

The first six audits found mistakes, and all are corrected here. With the last correction all tests passed with the sanitizers, `tests/audit.py` (seed 909, 5,031 inputs), `tests/audit_action.sh` and `tests/unharmed.sh` found nothing, and libFuzzer ran nine minutes on each reader. Nobody has read all of the source again since then, so the count of clean audits is zero.

What stays open and is no reason to wait:

- Winbindex still has no install image of Windows 11 26H1 or 26H2, looked up on 31 December. For 26H1 it has only updates, and nothing for 26H2.
- Nobody has started programs on a clean Windows 10 or 11 desktop. The README says so.

How a release is made: the version is changed in `CMakeLists.txt`, `README.md` and `windows.yml`, and `CHANGELOG.md` gets a section. `tests/documents.cmake` fails if one is forgotten. The exe comes from the job `start` in `windows.yml`, so it is the one that was compared with a real Windows. The Linux program is built with `-static -s`. After the release the job `readme` runs the example of the README with it.

## First run on .NET, arm64 and 32-bit releases

Rule, written down on 26 December and put into this repository before any of these releases was downloaded, for version 0.1.11:

- The question is what somebody sees who runs `rscleanpc release.zip` for the first time, without any option, on a release that is not a normal x64 program. The earlier samples have few of these.
- The list comes from GH Archive, all 744 hours of May 2026, which no earlier sample used. Only the newest release of each repository in that month counts, and only zips from 0.2 to 300 MB whose name mentions no other system. Repositories in Scoop's Main or Extras at the commits named above are left out. Of several files with the same name except for numbers, only the first in the list counts, because forks publish the same files.
- Three groups: `arm64` has "arm64" or "aarch64" and "win" in the file name. `x86` has "x86", "win32", "i686" and the like and no sign of another processor. `dotnet` is taken from all other names, with "win" in it if there is one. Each group is sorted by repository and shuffled by Python's `random` with the seeds 20270102, 20270103 and 20270104.
- The lists of download addresses stay out of the repository, because they name other people's projects. These are their SHA-256 sums, so that they cannot be changed later:

| Group | Entries | Taken | SHA-256 of the list, one address in each line |
|---|---|---|---|
| arm64 | 1,552 | the first 60 with an arm64 program or DLL | `d1a92d9046e7e19ec1749802f568211d30053bfc1ae86f3617fc8061b9bc9f5a` |
| x86 | 211 | the first 60 with an x86 program or DLL that is not only .NET | `0f6d6baaf6444be03ca9fc15e2b40de2d53374fabd4a3edb33e7cc3970dbd6a1` |
| dotnet | 12,957 | the first 100 with a .NET program | `e6f47adf3f1447100b01db87b03d3e32046037eb35ca2bc0fe6c8c1f16807d45` |

- What is in a release is decided by pefile. A download that fails is counted and not replaced.
- An error or a warning is wrong if what it says is not true of the files, as in the third sample. "Could not be read" for a sound file is wrong too. So is exit code 2 when the only reason is that rscleanpc does not know the processor. It is counted on its own, because the report says so honestly, but the build of that person stops.
- Each error and warning is checked with other programs: imports, processors and versions with pefile, references between .NET files with System.Reflection.Metadata, and what Windows has with delvewheel's list. The same script looks for missing DLLs that rscleanpc does not report.
- More than 1 in 50 releases of a group with a wrong error is too many, and more than 1 in 10 with a wrong warning. For groups of 60 and 100 no wrong error means a true rate of up to 4.9% and 3.0% (one-sided 95% limits).
- Each cause of a wrong result gets a failing test before it is fixed.

Results of 0.1.11, 26 December. The 60th arm64 release was at place 74 of its list, the 60th x86 one at 93 and the 100th with a .NET program at 1,064.

| | arm64 | x86 | dotnet |
|---|---|---|---|
| releases | 60 | 60 | 100 |
| with an error | 1 | 15 | 7 |
| with a wrong error | 0 | 0 | 0 |
| with a warning | 1 | 7 | 37 |
| with a wrong warning | 1 | 0 | 1 |
| exit code 2 only because arm64 was not supported | 57 | 0 | 0 |
| a sound file "could not be read" | 0 | 0 | 6 |
| nothing to check, because there are only .NET DLLs | 0 | 0 | 20 |

- For an arm64 release the first run nearly always ended with exit code 2, which stops a build. That is a failure, and it hides real problems: in 11 of the 60 a program or DLL needs the Visual C++ runtime, and the package does not have it. So arm64 is supported now, see the next section.
- Five .NET releases have a DLL from a Python package whose version block lies at a wrong address. Windows does not care about it. Only the version of a Visual C++ runtime is ever used, so only there it is still a reason to stop. The sixth zip uses LZMA, which the README names as not supported.
- The wrong warning in the arm64 group was found only in the second round, see there.
- The one in the dotnet group was right about the missing functions, but it said that Windows has its own copy of `libglib-2.0-0.dll`. That sentence belongs to DLLs that Windows really has.
- 20 of the 100 are plugins without a program. The report said that no DLL could be read, which was not true. It says now that a .NET DLL needs a program to be checked, and it still ends with exit code 2, because nothing was checked.
- `microsoft.windowsappruntime.dll` was missing in two releases. The report says now that the Windows App Runtime installs it.
- Every .NET version that a warning asks for is in the settings of that program. The second script found no missing DLL that was not reported.

## arm64

Which DLLs Windows for arm64 has: Winbindex has data for it (`winbindex-data-arm64`, commit 61d152e0), but only from updates and not from install images, so a list made from it would lack what was never updated. The x64 list has 3,320 names for Windows 10 22H2. 3,159 of them are in System32 of an arm64 update too. Many of the other 161 are for App-V, HoloLens or Intel and AMD processors. So the x64 list is used for arm64. A name that only x64 has would be a problem that is not reported. The arm64 data also has 773 names that the x64 list does not have. Many belong to Windows Server, like `msvcp120.dll`, so they were not added.

Rule for a second round, written down on 26 December and put into this repository with the code before any of these releases was downloaded:

- The next 60 releases with an arm64 program or DLL from the same list, from place 75 on, and the code of this commit.
- Everything else is as above. Wrong are errors, warnings and exit code 2.
- The list is also compared with System32 of a real Windows 11 for arm64, on a runner of GitHub, and small arm64 programs are started there (job `arm64` in `windows.yml`). A name that rscleanpc takes for a part of Windows and that is not there is read and counted.

Results, 26 December. The 60th was at place 145.

- 4 releases have errors, all about the Visual C++ runtime or, for a plugin without its host program, about the DLLs of that program too. None is wrong. No release ended with exit code 2. With 0 of 60 the true rate of wrong errors could still be up to 4.9%.
- 5 releases have warnings, and one of them was wrong. Microsoft's runtime for arm64 has a `vcruntime140_1.dll` that looks like an x64 file and uses a `vcruntime140.dll` for arm64. The second one is made for both ([Arm64X](https://learn.microsoft.com/windows/arm/arm64x-pe)), so they do fit. One release of the first round has the same pair. A test showed it, and now a file with this mark is accepted as a partner. The mark is `CHPEMetadataPointer` in the load configuration, which llvm-readobj shows too. None of the 2,104 x64 files in 40 of the .NET releases has it.
- Windows 11 25H2 for arm64 on the runner has 3,272 of the 3,386 names in the list. 92 of the other 114 are not in any arm64 update either, for example `d3d8thk.dll` and `ntvdm64.dll`. They count as missing on arm64 now (`src/not_on_arm64.inc`). The other 22 were in updates, so they may be optional parts or belong to other versions, and nothing was changed for them. The largest group is iSCSI.
- Small arm64 programs on that PC, after its Visual C++ runtime had been renamed and with only the folders of Windows in `PATH`:

| Program | Windows | rscleanpc |
|---|---|---|
| static runtime | starts | no errors |
| dynamic runtime, not shipped | 0xC0000135 | error |
| debug runtime | 0xC0000135 | error |
| dynamic runtime, shipped | starts | no errors |
| own DLL shipped | starts | no errors |
| own DLL missing | 0xC0000135 | error |
| own DLL without a needed function | 0xC0000139 | error |
| own DLL for x86 | 0xC000007B | error |
| own DLL in a subfolder | 0xC0000135 | error |
| own DLL missing, but delay-loaded and never used | starts | warning |
| own DLL passes its functions on to a second one, and that one to a third, since 0.3.1 | starts | no errors |
| the same without the third DLL | 0xC0000135 | error |
| the same, and the third lacks one of the functions | 0xC0000139 | error |
| the same, and the third is called `last.part.dll` | 0xC0000135 | error |

| own DLL is for x86 or x64 and has only data, since 0.3.8 | starts | no errors |
| the same, and the DLL has a function that nothing calls | 0xC000007B | error |

The first try showed why a developer's PC is no test: the program without its runtime started, because some other program had the DLL in a folder of `PATH`.

The job was run again for 0.3.3 on 26 December, and once more after 0.3.7 with the last four programs. All 14 older ones gave the results in the table. Of the new ones, those whose DLL has only data started, and 0.3.7 had an error for them. Since 0.3.8 it has none.

After these changes the 120 arm64 releases have the same 14 with errors, and warnings in 9.

## .NET programs

Two ideas were measured on both samples on 25 December, before any code was written. 57 of the 446 releases that could be read have .NET programs.

Not added: the native DLLs that .NET files call. Their names are in the metadata (table ModuleRef), and up to 0.1.3 the report wrongly said that they are not. 49 releases have such calls, and in 26 of them a name is neither in the package nor part of Windows. All of those names were read. They are libraries for Linux and macOS, parts of the .NET runtime itself, DLLs of drivers and other optional programs, or DLLs that the program unpacks on its own. I found no real problem among them, so a warning would only be noise. The report still says that these calls are not looked at.

Added in 0.1.5: the .NET that a program asks for. A new Windows has .NET Framework 4 in one version and nothing else. That gives three rules, each with the page from Microsoft:

- A program that was published without the runtime needs a separate one, such as the .NET 8.0 Desktop Runtime. This is in its `.runtimeconfig.json`, or in the copy of that file inside a program packed into a single file. [Without the runtime it shows a message with a download link](https://devblogs.microsoft.com/dotnet/?p=40615).
- A program built for .NET Framework 2.0 to 3.5 needs version 3.5, which [Windows does not turn on by itself](https://learn.microsoft.com/dotnet/framework/install/dotnet-35-windows), unless its `.exe.config` allows version 4.
- When the `.exe.config` names a newer .NET Framework than Windows has, [the program does not run](https://learn.microsoft.com/dotnet/framework/configure-apps/file-schema/startup/supportedruntime-element). Windows 10 22H2 [comes with 4.8](https://learn.microsoft.com/dotnet/framework/install/versions-and-dependencies).

10 releases get such a warning. A separate script had found the same 10 before. Before 0.1.5, 6 of them got a note, 2 got no hint, and for 2 the report said that nothing was checked. It is a warning and not an error, because the user is told what to install. `--allow dotnet` turns it off.

.NET programs without native code count as checked now. 14 releases have nothing else, and rscleanpc used to end with exit code 2 for them. The errors in both samples are the same as before.

The rules were tried in the same Windows Server Core 2022 container, which has .NET Framework 4.8 and no other .NET. Five small programs were started there, and more were added later:

| Program | Windows | rscleanpc |
|---|---|---|
| built for .NET Framework 4 | starts | no warning |
| the same, and its settings ask for 4.8.1 | 0x80131700 | warning |
| the same, marked as built for .NET Framework 2.0 | 0x80131700 | warning |
| .NET in a single file, without the runtime | 0x80008083 | warning |
| .NET in a single file, with the runtime | starts | no warning |
| .NET next to the program, complete, since 0.1.9 | starts | no warning |
| the same without `app.dll` | 0x8000809A | error |
| the same without `hostfxr.dll` | 0x80008083 | error |
| the same without `hostpolicy.dll` | 0x80008083 | error |
| the same without `coreclr.dll` | 0x80008087 | error |
| the same without `clrjit.dll` | 0x80131506 | error |
| the same without `System.Private.CoreLib.dll` | 0x80008089 | error |
| the same without a DLL that it needs later | starts | warning |
| built for .NET Framework 4, with a DLL of its own, since 0.1.10 | starts | no warning |
| the same without that DLL | 0xE0434352 | warning |
| the same, but the program needs the DLL only later | starts | warning |

Limits: single-file programs from .NET Core 3 are not recognised, and only the name of the runtime is read, not whether a newer one would do.

## When to stop

- If a rival finds the same problems on the same releases with no more false alarms, stop and say so. Checked on 25 and 31 December: neither does. Tool B would if it knew what Windows contains.
- If more than 1 in 50 releases in the second or third sample gets a wrong error, no such version is released until that is fixed. Measured on 25 December: 2 of 288 and 0 of 290.

## Known limits

Linking the runtime into the program removes most of this problem. Someone who already does that gains little beyond proof that it worked.
