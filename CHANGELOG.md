# Changes

Versions before 0.2.0 are also described in their releases. How each number was measured is in [PLAN.md](PLAN.md).

## 3.1.0, 1 January 2027

Only corrections, and no new feature.

- `--since` named every DLL of a finding as new or gone when only one of them was. It also says now that a .NET program for every processor no longer runs on x86, lists all processors that are left, and leaves out programs that you skip.
- A program in an `.msi` got an error when its Visual C++ 2005 or 2008 runtime comes from a merge module, which puts it into WinSxS. The same for a DLL that goes into a folder `System32` below the one of Windows.
- A program counted as damaged when its header names a wrong place for the relocation table. Tools that change the icons of a program can leave that behind, and Windows starts it all the same.
- When the package has a file with the name of an API set that Windows knows, the functions behind that set are checked now.
- The line about the oldest Windows counts a DLL that only versions have which are older than the supported ones.
- When the exe of one .NET program was damaged, another program without its own .NET could get a wrong error.
- Settings files of .NET in UTF-16, or with a byte order mark, were not understood, and missing DLLs could go unnoticed.
- "same for" left out a DLL in the top folder that lacks a function it imports from itself.

## 3.0.0, 1 January 2027

**Says what is different since the last release.** `--since app-1.1.zip` compares the release with an earlier one, and the input `since` of the action does the same.

- It names errors and warnings that are new or gone. When a missing DLL was in the earlier release, it says where.
- It says when the release needs a newer Windows than the earlier one, or a DLL that older versions of the Visual C++ runtime do not have.
- It says when a program no longer runs on x86, x64 or arm64.
- Either release can be a folder, a zip or an `.msi`. The exit code is that of the new release. It is 2 when nothing could be checked in the earlier one.
- In a workflow, what got worse is also a notice on the page of the run.

## 2.0.0, 1 January 2027

**Reads `.msi` installers.** Until now only a folder or a zip could be checked. Give it the finished `.msi`, and it checks what would be installed. Nothing is run, installed or written to disk.

- The report names the files as they are after the installation, such as `Program Files/App/app.exe`. DLLs that the installer puts into System32 are found by every program.
- It reads cabinets that are stored, or compressed with MSZIP or LZX. What it cannot read is listed, with exit code 2.
- When the `vc_redist` of Microsoft is in the table `Binary` of the installer, the missing runtime is a warning and no error.
- `path` of the action takes an `.msi` as well, so `dist/*.msi` works.
- `setup.exe` files cannot be read. An `.msi` inside a zip is still one line under "not checked".

Nothing changed in how folders and zips are checked.

## 1.0.0, 1 January 2027

**The report says what the oldest Windows is that your programs start on.** Until now rsCleanPC knew which DLLs Windows has, but not which functions are in them. A program that imports `CreatePseudoConsole` does not start on Windows 10 1803, although `kernel32.dll` is there.

- A new line near the end names the oldest Windows that has everything the programs load at start, and what the version before it lacks.
- There is a warning when the Windows given with `--windows` lacks a function or a whole API set that is needed at start. With `--fail-on-warnings` such a release ends with 1 now.
- The list of API sets is newer and has 175 more names. Some releases had a line under "not checked" because of a name that was not in the old one.
- The DLLs of a debug build that are in the package are followed like all others. Before, a program could end with 0 although one of these DLLs lacked another one, or a function.
- A folder and a zip with the same files give the same report. In a folder, a program with the name of an `.msi` installer of the runtime counted as that installer, one with the name of an archive was listed as one, and a file of one byte could be read in another way than in a zip.
- `--allow` for a DLL that is in the package no longer hides what that copy needs itself. Before, such a program could end with 0 although a runtime was missing.
- A .NET program that lacks a part of .NET is an error also when another .NET program in the package is left out with `--skip` or is damaged.
- `--skip` also takes archives and 16-bit programs that the report names, and no longer says "no such file" for them.

## 0.3.15, 31 December 2026

The program was given hostile files, and this is corrected:

- It could run for minutes or longer on a package made for that: names with thousands of `./`, thousands of folders with the same DLLs or with installers of the runtime, thousands of programs that need the same DLLs, .NET files that all refer to each other, a file full of `.exe` or of beginnings of zips, a very long name of a .NET program or in a `.deps.json`, the same file name thousands of times in one zip, a zip with millions of empty blocks, a program whose sections all show the same part of the file, thousands of links to one file, and thousands of findings that are nearly the same, the same DLL for another processor thousands of times, or an installer of the runtime in a folder with a very long name. A search that takes too long ends with exit code 2 and says so. As a last resort, the program stops itself after ten minutes of processor time, also with 2.
- A small zip could make it use many gigabytes of memory, and so could a manifest that names thousands of folders, a long path of a file with thousands of problems or missing DLLs, and millions of missing functions. There is a limit now, and files beyond it count as not read.
- Built with `-D_GLIBCXX_ASSERTIONS`, as some Linux distributions do with everything, it aborted on nearly every zip. The programs of the releases are not built like that.
- There is also a limit for programs and DLLs that repeat the same names thousands of times and for files in a zip that unpack to more than twenty times their size. None of 641 real releases needs even a hundredth of it.
- The name of a missing function is cut after 1,000 letters in the report.
- Links that lead to each other ended the check of the whole folder. They are left out now, like links to nothing.
- It waited forever when it was given a pipe instead of a file.
- It ended with 0 when the report could not be written, such as on a full disk. That is 2 now.
- The action printed the name of each release as it is. A name with a line break of either kind (`\n` or `\r`) could give GitHub a command, and one that begins with `-` was taken for an option. The line now begins with `checking`. Error messages of the program no longer repeat line breaks and other control characters from the command line.

## 0.3.14, 31 December 2026

- The action builds the program in a folder of its own and no longer in the folder of your project. The `path` you give still counts from the folder of your project. If you use the action, please update to this version.
- `*.vshost.exe` files, which old versions of Visual Studio made for their debugger, are one line under "not checked" instead of a warning.

## 0.3.13, 31 December 2026

- A program or DLL with a hole of zeros in the middle of its code is reported as damaged when the checksum in its header is wrong as well. That is exit code 2. Of 338 folders with such a file for which 0.3.12 gives exit code 0, it finds 39. Most of the others have no checksum, or the hole is not in the code.
- None of 59,841 programs and DLLs in 3,716 releases that nobody damaged is reported by this.
- A program for .NET Framework that has its DLLs inside in a zip got a warning that they are missing, unless the name of the zip said what it is.

## 0.3.12, 27 December 2026

Exe, DLL, zip, settings and installer files were damaged on purpose in more than 2,800 ways, to see whether the report still says that everything is fine. This is corrected:

- An exe or DLL that is empty or has only zeros, and an exe that is something else, such as the web page of a failed download, was a line under "not checked" with exit code 0. It could not be read, and that is exit code 2.
- The same for a program or DLL that has its full size but only zeros from some place on, for one that was cut off after its first bytes, and for headers that Windows refuses, such as sections that do not follow each other.
- Programs made with PyInstaller, single-file .NET programs, and installers made with Inno Setup or NSIS have most of their data behind the program. When that was cut off, the report did not notice.
- A `vc_redist` that was cut off, damaged or replaced by a web page counted as an installer of the runtime. The report then had only a warning, or a note when a program runs it, although the runtime is missing.
- `.runtimeconfig.json`, `.deps.json`, `.exe.config` and `.exe.manifest` files that end too early were read as far as they went.
- In a zip, a program with a damaged first byte was taken for some other kind of file. The list of files could be longer than the end of the zip says, and then the last files were left out without a word. A file whose own header does not agree with the list is reported too, because other programs refuse to unpack it.

Also changed:

- An exe that is marked as a DLL is reported, because Windows does not start it.
- The files that macOS adds to some zips, such as `._app.exe`, are ignored.
- Large packages take about a quarter less time.

## 0.3.11, 27 December 2026

The other 125 errors and warnings that 0.3.9 gives for those 533 releases were compared with the files, and 100 from 251 new releases. Three and one were wrong. This is corrected:

- When a program lacks a DLL that lies in another folder, and a program that PyInstaller or cx_Freeze starts needs the same one, the second was named under "same for" of the error. It has a warning of its own now, because it may start.
- With several installers of the Visual C++ runtime in a package, the report looked only at the first one. It said that no program seems to run it, though one offers to run another.
- Zips made in China or Japan can have the names of the files in an old code page and once more in UTF-8. The report shows the second ones now, and no longer `????.exe`.
- "same for" left out a DLL that needs the missing one only because it passes a function on to it.

## 0.3.10, 27 December 2026

120 of the 245 errors and warnings that 0.3.9 gives for 533 releases were compared with the files. Two were wrong. This is corrected:

- In a package made with cx_Freeze, the programs below its `lib` folder "will not start" when a DLL is in `lib` itself. cx_Freeze puts that folder into `PATH`, so this is a warning now, like the `_internal` folder of PyInstaller.
- "same for" also named files that do not need the DLL in the first line, but only one of those under "also".
- In a program or DLL packed with UPX, the table of the DLLs that it loads later is packed too. The report took what lies at its old address for names of missing DLLs, or said that the file cannot be read and ended with exit code 2.
- `wininst-7.1.exe` and the other installer templates in the `distutils` folder of a bundled Python are no longer errors. Nobody starts them there. The report says how many were left out.
- Packages made with Unreal Engine can have `boost_python311-mt-x64.dll` without Python. When nothing in the package uses it, that is a line under "not checked" and no warning.

## 0.3.9, 27 December 2026

The lines under "not checked" were compared with the files of 533 releases that had never been opened. This is corrected:

- The number of .NET files left out those with native code, such as those that were compiled in advance. In a game made with MonoGame it said 83 where there are 171.
- When a package has the same program for several versions of .NET, the libraries of one folder were taken for those of another. The report then asked whether DLLs are needed that belong to .NET 8.
- Files with a name such as `list.zip` that are no archives are no longer counted as archives.
- "Only holds data" was more than the report knew about a DLL. It says now that nothing in the DLL can be called.

Also changed:

- A DLL that is in the package but damaged was reported as "not in the package" as well. If the only program was damaged, its DLLs were treated like a library. Now the report only says that these files cannot be read.
- A game made with Unreal Engine 5.3 got an error for `xinput1_3.dll`, though its installer brings that DLL. The installers of 5.3 to 5.5 have the same parts of the old DirectX as the one of Unreal Engine 4, and the report knows that now.

## 0.3.8, 27 December 2026

Every "why:" line was checked on 237 releases that had never been opened, and 11 of 151 were wrong. This is corrected:

- A .NET program whose settings allow a newer version "needs the .NET 6.0 Runtime or a newer one" now. The templates of MonoGame have that setting. Before, the report named only the old version.
- A DLL that no program needs at its start was listed as "not in the package" when the package had it for another processor. The list says "only there for x64" now.
- Debug DLLs come with the Windows SDK too, and not only with Visual Studio.
- The report no longer says more than it looked at. For example, it said that nothing shows that users run the installer of the runtime, but it only looks at the programs and not at a README.

Wrong warnings and errors:

- In a package with several programs, a plugin was compared with the DLLs of the first one. Now it is the nearest one above the plugin.
- A game made with Unreal Engine 4 got an error for `xinput1_3.dll` and other DLLs of the old DirectX, though its installer brings them.
- A .NET library that is built like a program, such as `MonoMod.RuntimeDetour.HookGen.dll`, got a warning about .NET Framework 3.5.
- An arm64 program can use a DLL for x86 or x64 that has only data. That was an error.

## 0.3.7, 26 December 2026

Every "fix:" line was followed on 205 releases that had never been looked at. In 37 of 93 cases it did not help, or only a part of it did:

- When a DLL needs the runtime, the advice was to build the program with `/MT`. That is no use for a DLL that comes finished, such as those of Qt or SDL. The report now says first to ship the runtime, and names the files that would have to be built again. The same goes for `-static` with MinGW and for debug builds.
- A copy of `msvcp140.dll` is not enough for an x64 program, because that DLL needs `vcruntime140_1.dll`. The report names what else has to be shipped, for other versions of Visual C++ and for MinGW too.
- For a plugin in a folder of its own, the runtime was to go next to the plugin. Whether Windows looks there depends on the program, so the report names both folders.
- For a runtime that is too old, the report says which version is new enough. Before, it was "the ones that come with your newest compiler", and somebody who packs a Python program has none.
- `d3dcompiler_43.dll` may be shipped. It is in the same NuGet package as `d3dx9_43.dll`.

Also changed:

- A DLL for x86 that has only data, such as `icudt64.dll` of older versions of ICU, was "for x86, not for x64". Windows loads it into an x64 program, so nothing is said now.
- The launcher templates of setuptools in a bundled Python are no longer errors. Nobody starts them where they are. The report says how many were left out.
- When a package has a plugin for x64 and for arm64, the example in the report is the one that a program in the package can load.

## 0.3.6, 26 December 2026

The advice of 0.3.5 was followed on a real Windows, and the rest of it was compared with what Microsoft writes. This was wrong or incomplete:

- For a DLL of Visual C++ 2005 or 2008, the advice was to put it next to the program. Such a program still does not start. It needs a manifest and a folder such as `Microsoft.VC90.CRT`, and the report says so.
- `vccorlib140.dll` has no static version, because the compiler does not allow `/MT` for C++/CX. The report recommended it.
- A program that needs `jvm.dll` at its start needs two folders of Java in `PATH`, and the report named only one of them.
- For a program that needs a separate .NET, the report now says for which processor to publish it. Without `-r`, a build on another system does not make a program for Windows.
- A program for .NET Framework 2.0 to 3.5 does not have to be built again to run with version 4. A line in its `.exe.config` is enough.

Also changed:

- `--windows 11-26H1` and `--windows 11-26H2` still do not work, because there is no list of their DLLs yet. The message says now which version to use.

## 0.3.5, 26 December 2026

The advice in the reports was compared with what the makers of the DLLs write. This was wrong or incomplete:

- `vcomp140.dll` and `vcamp140.dll` have no static version, and C++/CLI does not allow `/MT`. The report recommended `/MT` for them too. It says now that the DLLs have to be shipped.
- For a DLL that only some versions of Windows have, the advice was to ship it. It is now to load it only where Windows has it, or to raise the oldest Windows, and the report says when Windows 11 25H2 no longer has it. `directml.dll` may be shipped, and the report names its NuGet package.
- Microsoft does not allow giving `libomp140.x86_64.dll` to users. The advice was to ship it.
- A program that needs `jvm.dll` at its start does not find it only because Java is installed. The report mentions `PATH` now.
- The report knows more DLLs of the old DirectX runtime (`d3dcompiler_33.dll` to `d3dcompiler_43.dll`, `d3dcsx`, `xapofx1`), of NVIDIA's driver (`nvcuvid.dll`, `nvml.dll`, `nvofapi64.dll`) and of GCC (`libgfortran`, `libquadmath`, `libssp`, `libatomic`). `d3dx9_43.dll`, `d3dx10_43.dll` and `d3dx11_43.dll` may be shipped since Microsoft has a NuGet package for that.

Also fixed:

- The version in an `.exe.config` file could send commands to a terminal or start a line of its own in the report.

## 0.3.4, 26 December 2026

- The action found nothing when `path` had both a `*` and a `[`, as in `dist/app [x64] *.zip`. Only `*` is special there now, as the README says.
- For `opencl.dll` the advice was to ship it, and for `nvencodeapi64.dll` there was none. The report says now that a graphics driver installs them.

## 0.3.3, 26 December 2026

- On Windows, a release with a path of 260 characters or more ended with exit code 2. The message said that the system cannot find the path, or that the folder does not exist.

## 0.3.2, 26 December 2026

- A 32-bit program from Visual C++ 6 that loads a DLL later ended with exit code 2. The names of the functions that it takes from that DLL could not be read.
- The line about several files for another processor said "2 file for another processors".

## 0.3.1, 26 December 2026

- A DLL can pass a function on to a second DLL, and that one to a third. The third was not looked at. It is an error now if it is missing or lacks the function.
- The line "how:" left out a DLL when only a function that was passed on led to the next one.
- In a package without a program, a missing DLL is always a warning, unless it is a runtime. 0.3.0 made an exception for libraries, and that did not prove its worth.
- A name in `.deps.json` could send commands to a terminal or start a line of its own in the report.
- A package without a program in which hundreds of DLLs all load each other could take hours. The check stops after about half a minute, says so and ends with exit code 2.

## 0.3.0, 26 December 2026

- In a package without a program, a missing DLL is a warning. The program that loads a plugin usually brings it. It is still an error if only a library in the package needs the DLL, or if it is a runtime of Visual C++ or MinGW.
- DLLs that are missing for the same reason are reported together. A plugin without its program got one error for each DLL.
- A package in which thousands of DLLs load each other is checked in seconds instead of minutes.

## 0.2.0, 26 December 2026

New:

- Programs for arm64 are checked. Before, a package with nothing else ended with exit code 2.
- A small file that is made to keep the program busy for hours is refused or read quickly. That covers a program with thousands of mixed up sections, zip entries that share the same data, and settings with elements that never end.

Fixed:

- A program or DLL over 2 GB in a folder was read into memory as a whole. It is named as not read now, as in a zip.
- A damaged version block ended the check with exit code 2. Windows ignores it, and now rsCleanPC does too, except in a Visual C++ runtime. Five of 100 .NET releases had such a file, from a Python package.
- When a DLL that is needed later lacks a function, the report could say that Windows has its own copy of it, which was not true.
- A package with nothing but .NET DLLs was said to have no DLL that could be read. The report says now that such DLLs need a program to be checked.
- A missing `microsoft.windowsappruntime.dll` is said to come with the Windows App Runtime.

## 0.1.11, 26 December 2026

- Names in `--allow` that had no effect are listed.
- `fail-on-warnings` in the Action accepts only `true` and `false`.
- A single exe as input, and exit code 2 for a wrong command, are explained.

## 0.1.10, 26 December 2026

- A program for .NET Framework gets a warning when it refers to a DLL that is neither in the package nor part of .NET Framework.
- A DLL that `.deps.json` lists and nothing uses is no longer a warning.
- File names that are not UTF-8 are shown with `?`.

## 0.1.9, 26 December 2026

- A published .NET program without its own DLL, its `.runtimeconfig.json` or a part of the .NET that it brings is an error.

## 0.1.8, 25 December 2026

- `--skip` leaves out programs that do not have to work.
- Problems of a program that does not end in `.exe`, `.com` or `.scr` are warnings.
- `msvcm80.dll`, `msvcm90.dll` and two API sets were reported by mistake.
- The Action finds a zip with square brackets in its name.

## 0.1.7, 25 December 2026

- Unreal packages, which start the runtime installer on their own, get a note and no warning.
- A manifest in a separate file is read.

## 0.1.6, 25 December 2026

- Programs made with Godot that carry their data inside are read correctly.
- Deflate64, programs packed with UPX and drivers made with old tools can be read.

## 0.1.5, 25 December 2026

- A .NET program that needs a .NET runtime which is not in the package gets a warning.

## 0.1.4, 25 December 2026

- A runtime that comes with the compiler is no longer called too old, and a DLL with only icons or texts is no warning.
- The report names what installs a DLL, such as a graphics driver.

## 0.1.3, 25 December 2026

- Programs from Visual C++ 2005 and 2008, and helper programs of PyInstaller packages, got a wrong error.

## 0.1.2, 25 December 2026

- Files that are cut off are reported, and a Qt program without `qwindows.dll` gets a warning.

## 0.1.1, 25 December 2026

- An old `msvcp140.dll` that crashes with a newer `std::mutex` is an error.
- Every finding says which program is affected, why, and what to do.

## 0.1.0, 25 December 2026

First version.
