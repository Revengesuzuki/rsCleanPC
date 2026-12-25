# rsCleanPC plan

Written 25 December 2026. Final version due 23 January 2027, deadline 25 January 2027.

Will your Windows build start on a PC that has never seen Visual Studio?

## Decision

Go, with a narrow scope. No maintained tool was found that reads a whole release folder on Linux, knows which DLLs a clean Windows has, fails the build when the Visual C++ runtime is missing, and compares runtime versions.

Two small tools from December 2026 come close, so the difference has to be shown with numbers, not claimed:

| Tool | What it covers | What it leaves open |
|---|---|---|
| steam-release-doctor | Whole folder, runs on Linux, exit code 1, has an Action | A missing Visual C++ runtime is information only and a debug runtime is a warning. No runtime version check. Made for Steam builds. |
| PEDep | Static, exit code 1 | Takes named files, not a folder. On Windows it also looks in the current PC's System32. No runtime version check. |
| delvewheel | Good Windows DLL list, "runtime too old" rule | Python wheels only. |
| dependency_runner | Runs on Linux | Needs a copy of a real Windows folder. No failing exit code found. |
| checkdll, dll-resolution-explainer, WinDepends | Inspect the current PC | A developer's PC already has the missing file. |

This comes from reading their READMEs and source on 25 December. None of them has been run next to rsCleanPC yet.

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

## Version 0.1

Input: a folder or a zip. Output: text, or GitHub annotations in the Action. Exit code 0 for no findings, 1 for findings, 2 when the check could not run.

Errors:

- a DLL needed at start that is neither in the package nor in the chosen Windows version, including the Visual C++ runtime
- a debug runtime import
- a packaged DLL that lacks a function another packaged file imports from it
- a packaged DLL built for the wrong processor

Warnings:

- the same problems in delay-loaded DLLs or in files no exe needs at start
- a DLL that is packaged where Windows will not look for it
- a packaged runtime older than the linker version of a file that uses it
- a runtime installer in the package, because nothing shows that the user runs it
- a DLL that only some Windows versions or editions have

Each finding names the file, the DLL, the importing chain from the exe, and the fix (static runtime, or which DLL to ship). A project that documents the requirement can allow it by name.

Reported as "not checked", never as passed: DLLs loaded by name while running, .NET P/Invoke, unknown API sets, files built by linkers that do not record a toolset version, and installers.

## Windows DLL list

Generated from Winbindex (GPL-3.0), using only the records taken from Windows install images, with the first Windows build for each DLL. Default target: Windows 10 22H2. delvewheel's list (MIT) is a cross-check. A DLL that differs between the two is looked at by hand.

## Order of work

1. By 31 December: PE reader with bounds checks, fuzzed with damaged files; the list generator.
2. By 5 January: resolution rules, findings, exit codes, tests with small binaries built by MinGW and lld.
3. By 10 January: Action, zip input, README, working 0.1. Run steam-release-doctor and PEDep on the same releases and record what each one finds and gets wrong.
4. By 20 January: a second random sample that was not used while writing the rules; the runtime version rule; fixes.
5. From 21 January: audit and bug fixes only. Final version on 23 January.

Real Windows check: start test programs in a Windows Server Core container on GitHub Actions, by hand and only a few times. First confirm the container has no Visual C++ runtime. One runtime-dependent program must fail there and its static twin must start.

## When to stop

- On 10 January, if a rival finds the same problems on the same releases with no more false alarms, stop and say so.
- If more than 1 in 50 releases in the second sample gets a wrong error, 1.0 is not released until that is fixed.

## Known limits

Linking the runtime into the program removes most of this problem. Someone who already does that gains little beyond proof that it worked.
