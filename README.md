<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/banner-light.webp"><img width="100%" src="docs/images/art/banner-dark.webp" alt="rsCleanPC. A computer screen made of jigsaw pieces, one of them missing."></picture>

> The code execution cannot proceed because VCRUNTIME140.dll was not found. Reinstalling the program may fix this problem.

Your users get this message and you do not. Visual Studio put that file on your PC, and it is on the build server too, so the program starts everywhere you try it.

rsCleanPC reads a finished release, works out what Windows has to load before the program can start, and compares that with what a freshly installed Windows has. It reads the files without running them, so it also works on Linux.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/how-light.webp"><img width="100%" src="docs/images/art/how-dark.webp" alt="Three steps. Give it a finished release. It works out what Windows has to load. It names what a new Windows does not have."></picture>

```console
$ rscleanpc app-1.2.zip
error: app.exe will not start: vcruntime140.dll is missing
  why: It belongs to the Visual C++ runtime. The package does not have it, and neither does a new Windows.
  how: app.exe -> own.dll -> vcruntime140.dll
  fix: Put it next to app.exe. Or link the runtime into own.dll, if you build it yourself (/MT in Visual C++, crt-static in Rust).

2 files checked for Windows 10 22H2 and later: 1 error, 0 warnings
oldest Windows: Windows 10 1607 with its updates, or an older one that was not looked at.
DLLs that a program loads by name while running cannot be seen here.
```

I tried it on 720 Windows zip releases from GitHub, picked at random: 430 from Scoop's lists and 290 from winget's. In 148 of them a program needs the Visual C++ runtime, and the package has neither the runtime nor its installer. For 134 of those, neither the README nor the files in the package mention it. Both lists have many command line tools, so other kinds of software may do better or worse.

I did not start those programs. rsCleanPC was never tried on a clean Windows 10 or 11 desktop, only on [Windows Server](#checked-on-a-real-windows). Of the 578 releases that it had not seen while I wrote the rules, 2 got a wrong error. The causes are fixed, see [How often it was wrong](#how-often-it-was-wrong).

## In a workflow

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/action-light.webp"><img align="right" width="110" src="docs/images/art/action-dark.webp" alt=""></picture>

Put it after the step that makes the release:

```yaml
- uses: Revengesuzuki/rsCleanPC@v3.1.0
  with:
    path: dist/*.zip
```

| Input | Meaning |
|---|---|
| `path` | A folder, a zip file or an `.msi` installer, not a single exe. With `*` it can match several, and each one is checked. |
| `windows` | The oldest Windows you support: `1809`, `22H2` (default), `11`, `11-24H2` and so on, back to `1507` |
| `allow` | DLLs that your users install themselves, or that the program brings which loads your plugin, separated by spaces. `dotnet` stands for every .NET runtime. |
| `skip` | Programs or DLLs that do not have to work, as the report names them, separated by spaces or line breaks. `*` stands for any text, as in `*/tools/*`, and also for a space in a name. |
| `since` | An earlier release, as a folder, a zip file or an `.msi`. The report then also says [what is different for users](#what-changed-since-the-last-release). |
| `fail-on-warnings` | `true` makes warnings fail too. The default is `false`. |

The action builds rsCleanPC from source each time, so the runner needs CMake and a C++20 compiler. GitHub's Ubuntu and Windows runners have both.

[rsCleanPC-example](https://github.com/Revengesuzuki/rsCleanPC-example) is a small project that uses it, with a release that passes and one that does not.

## On your own computer

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/install-light.webp"><img align="right" width="110" src="docs/images/art/install-dark.webp" alt=""></picture>

Download a release and unpack it. The folder has one program, `rscleanpc.exe` or `rscleanpc`, and there is nothing to install. The programs are not signed, so Windows may show a warning when you start the exe. On Linux, write `./rscleanpc` when you are in that folder.

To build it yourself, run `cmake -S . -B build -DBUILD_TESTING=OFF` and `cmake --build build --config Release`. The program is then in `build`, or in `build\Release` with Visual Studio. Without that option you also get the tests, which take longer to build than the program.

```sh
rscleanpc dist/
rscleanpc --windows 1809 --allow vulkan-1.dll app.zip
rscleanpc --skip "*/tools/*" app.zip
rscleanpc app-1.2-x64.msi
rscleanpc --since app-1.1.zip app-1.2.zip
```

A package can contain programs that nobody starts, such as a tool that some library brought along. They are errors like any other. Use `--skip` for them and not `--allow vcruntime140.dll`, which would hide the same problem in your own program. The templates for launchers and installers that a bundled Python has in `setuptools` and `distutils` are left out without that, and the report says so.

It exits with 1 when it found an error, and with `--fail-on-warnings` also for a warning. 2 means that something could not be read, that there was nothing to check or that the command was wrong, and a build should stop for that as well. 0 means no errors were found in what it could check. `rscleanpc --help` lists all options.

Near its end the report repeats the names you gave to `--allow` and `--skip`. A name with a typing mistake shows up there as "had no effect" or "no such file". When a DLL is in the package, `--allow` accepts that copy, but what the copy needs itself is still checked.

## The oldest Windows it starts on

> The procedure entry point SetThreadDescription could not be located in the dynamic link library KERNEL32.dll.

This is the other message that only your users see. The DLL is part of their Windows, but the function in it is newer than that Windows. Since 1.0.0 the report ends with a line you can use for your README:

```
oldest Windows: Windows 10 1809 with its updates. Windows 10 1803 does not have CreatePseudoConsole in kernel32.dll, which app.exe needs at start.
```

It looks at everything that Windows loads before the first line of your program runs, so the function can also be needed by a DLL that you got from somebody else. For a Qt program `qwindows.dll` counts as well, because no window opens without it. If the oldest Windows you support (`--windows`) lacks something, there is a warning with the way that leads to it.

I tried it on 534 releases from Scoop's lists. 36 need something newer than Windows 10 1607, and no line or warning was wrong. The report says so when nothing is known about a version, and leaves the line out when a file could not be read or the program needs an API set that is not in its list. With `--skip` for the file the line is there again, unless a program needs the file at start. It does not count what is delay-loaded or what a program asks for while it runs, because then the program decides what happens on an older Windows.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/divider-light.webp"><img width="100%" src="docs/images/art/divider-dark.webp" alt=""></picture>

## What counts as an error

A program in the package will not start because

- a DLL is neither in the package nor part of Windows
- it is a debug build, which needs DLLs that only Visual Studio installs
- the DLL is there but in a folder where Windows does not look
- the DLL is there but lacks a function that is imported from it
- the DLL is there but built for another processor
- it is a .NET program without its own DLL, its `.runtimeconfig.json` or a part of the .NET that it brings

One error is about a crash. If your compiler is Visual Studio 2022 17.10 or later and the package has a `msvcp140.dll` of version 14.37 or older, the program starts and then crashes at the first locked `std::mutex`.

You get a warning when the package alone does not settle it, or when the program starts and something may break later. Examples are a DLL that lies next to a different program of the package, a plugin with a missing DLL, a Qt program without `qwindows.dll`, a runtime older than the one that comes with the compiler, a DLL or a function that only some versions of Windows have, and a Visual C++ 2005 or 2008 program without its runtime, because Windows seems to have a copy for it. A `vc_redist` installer in the package is a warning too, unless a program in the package contains its name and so probably runs it, as in Unreal packages. Problems of a program whose file does not end in `.exe`, `.com` or `.scr` are warnings, because such a file may only be data.

A .NET program gets a warning when it needs a .NET runtime that is not in the package, .NET Framework 3.5, or a newer .NET Framework than your oldest Windows has. Users then see a message that tells them what to install. If that is fine for you, use `--allow dotnet`. A DLL that is nowhere in the package is a warning too when its `.deps.json` lists it and another file refers to it. A program for .NET Framework has no such list. It gets a warning when it refers to a DLL that is neither in the package nor part of .NET Framework.

Some DLLs belong to something else that users install, such as a graphics driver, Java, Npcap or the old DirectX runtime. The report names it, so you know what to write in your README.

A damaged file is no error but ends with exit code 2, under "could not be read". That is an exe or DLL that is empty, was cut off, has only zeros from some place on, has a hole of zeros in its code and a wrong checksum, or has headers that Windows refuses, an exe that is something else, such as the web page of a failed download, and a `.runtimeconfig.json`, `.deps.json`, `.exe.config` or `.exe.manifest` that ends too early. Programs that bring more data behind their code are checked for that as well when they come from PyInstaller (4.10 or later), a single-file `dotnet publish`, Inno Setup or NSIS. A damaged `vc_redist` does not count as an installer.

If the package has no exe, it is treated as a library or plugin, and every DLL in it has to load. A DLL that it lacks is a warning, because the program that loads it may bring that DLL. A missing runtime of Visual C++ or MinGW is an error. If you know that the program brings the runtime, use `--allow` for its DLLs.

### What changed since the last release

A new compiler can ask for a newer runtime, a library can call a function of a newer Windows, and a DLL can get lost while packing. With `--since` and the last release, the report says what is different for the people who update:

```console
$ rscleanpc --since app-1.1.zip app-1.2.zip
...
compared with app-1.1.zip:
  new: app.exe will not start: own.dll is missing. The earlier release has it as own.dll
  oldest Windows: Windows 10 1809, and Windows 10 1607 for the earlier release
  app.exe does not run on x86 any more, only on x64
```

It compares the errors and warnings, the oldest Windows, and the processors of programs with the same name. It says nothing about files that have only changed, about DLLs that are only needed later, or about a program that got another name. The exit code stays the same, except that it is 2 when nothing could be checked in the earlier release. In a workflow you can get the last release like this. Without one there is a note, and the release is checked as usual.

```yaml
- run: gh release download --pattern '*.zip' --dir last || true
  env:
    GH_TOKEN: ${{ github.token }}
- uses: Revengesuzuki/rsCleanPC@v3.1.0
  with:
    path: dist/*.zip
    since: last/*.zip
```

When there are several files, each one is compared with the one that has the same name except for the version. A version is found by its dots, as in 1.2 or 1.2.3, so `app-v2.zip` and `app-v3.zip` do not fit together.

I tried it on 472 pairs of releases that followed each other, from Scoop's lists. 451 have no difference. For 14 of the other 21 something got worse for some users, such as two DLLs that were missing from then on, a newer Windows that is needed, or no program for x86 any more. I read all 21. One more had a line because a library got a new number, which no longer happens.

### Installers

An `.msi` is checked like a zip with the files that it would install. Nothing is installed or unpacked to disk. The paths in the report are the ones after the installation, such as `Program Files/App/app.exe`, and a DLL that the installer puts into System32 counts for every program. When the installer starts the `vc_redist` of Microsoft from its table `Binary`, the missing runtime is a warning and no error.

I tried it on 119 installers from the GitHub releases of 93 projects in Scoop's lists. All of them could be read, and the 98,084 files inside are the same as the ones that `cabextract` takes out. 26 have an error. In 21 of these the Visual C++ runtime is missing, and in the other five a DLL lies in a folder where Windows does not look for it. I read these 26 reports and compared them with the tables of the installers, and found no wrong error. I did not install any of them.

A DLL that the installer puts into WinSxS, as the merge modules of Visual C++ 2008 do, counts for every program too.

A `setup.exe` made with Inno Setup, NSIS or another tool cannot be read.

## How often it was wrong

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/measured-light.webp"><img align="right" width="110" src="docs/images/art/measured-dark.webp" alt=""></picture>

I wrote the rules while looking at the first 142 of the 720 releases. The other 578 came in two rounds that the program had never seen. A third round was 325 releases made with Unity, Godot, Unreal and small game engines, and in 15 of those a program lacks the runtime.

| | 288 from Scoop | 290 from winget | 325 with a game engine |
|---|---|---|---|
| releases with a wrong error | 2 | 0 | 0 |
| releases with a wrong warning | 4 | 0 | 19 |

The causes are fixed. The 19 were Unreal packages, where the small exe at the top finds out that the runtime is missing and offers to install it. Before the third round I had also run the program on 447 Scoop releases to see that nothing had changed, and one that was not in the rounds above got more than a hundred wrong errors. It was made with Godot, which had put the program's data inside the exe. That is fixed too, in 0.1.6.

A last round was 100 zips over 500 MB. No error was wrong, but one was about old game files that only lie in a data folder, so those are warnings now. With 100 releases, up to 3 in 100 could still have a wrong error.

Then I ran 0.1.11 on 220 releases with .NET or for arm64 or x86, without any option, as somebody does the first time. No error was wrong, and two warnings were. But 57 of the 60 arm64 releases ended with exit code 2, because arm64 was not supported. Since 0.2.0 it is. On 60 more arm64 releases that version had no wrong error and one wrong warning. All of this is fixed.

Those rounds had few plugins, so I ran it on 163 releases with DLLs and no program, such as plugins for OBS Studio and mods for games. In the first 43, five had errors only because of DLLs that the program brings which loads the plugin. Since 0.3.0 those are warnings. In the other 120 no error was about such a DLL. 56 of them have an error, 55 because of the Visual C++ runtime. Some of those plugins probably work, because the program that loads them needs the same runtime, but the package does not show that.

For version 0.3.4 I took 300 releases from April 2026, none of which had been in a round before. 72 have an error, 69 of them because of the Visual C++ runtime, and 47 have a warning. None of these was wrong. One warning gave bad advice, and that is fixed.

For version 0.3.6 I took 205 releases from January to March 2026, 125 of them made with a game engine, and followed every "fix:" line as well. No error was wrong. One warning was, about a DLL for x86 that holds only data, because Windows does load that into an x64 program. In 37 of 93 cases the advice did not help, or only a part of it did. Most often it was to build the program in another way when a DLL from somebody else needs the runtime. 0.3.7 corrects all of that, and on 128 more releases two of 65 pieces of advice were wrong, which is corrected too. In three releases the only errors were about launchers of setuptools that nobody starts, and those are left out now.

For version 0.3.8 I checked every sentence after "why:" in the reports for 237 releases from October to December 2025. 11 of 151 were wrong. Six games made with MonoGame were said to need .NET 6 or 8, though their settings allow any newer version. The other mistakes were smaller ones about DLLs for another processor and about debug DLLs. Two more turned up in other releases of the list: a plugin was compared with the DLL of the wrong program, and a library was taken for a program. After that I took 167 more releases. All 107 reasons were right, but two games made with Unreal Engine 4 got a wrong error, because their installer also brings the old DirectX. All of this is fixed.

For version 0.3.9 I checked the lines under "not checked" on 275 releases from April to June 2025. 8 of 207 were wrong. Seven gave too low a number of .NET files, and one named DLLs of .NET 8 for a program for .NET Framework. One zip was damaged, and the report called DLLs missing that are in it but cannot be unpacked. On 258 more releases one of 177 lines was wrong. It took small texts with names that end in `.zip` for archives. Two games made with Unreal Engine 5.3 got a wrong error from 0.3.8, because their installer brings the old DirectX too. All of this is fixed.

For version 0.3.10 I took the same 533 releases, for which 0.3.9 has 245 errors and warnings, drew 120 of them and read the files behind each one. Two were wrong. One was an error about helper programs in a package made with cx_Freeze, which do start. The other was an error with one wrong name in it. 20 more were true, but nobody would notice, such as a missing Python for a library that Unreal Engine packs and no game uses. The rest showed two more mistakes, about files packed with UPX and about templates for installers in a bundled Python. All of this is fixed.

For version 0.3.11 I read the other 125 too. Three were wrong, and 0.3.10 had already corrected two of them. The third was the error about cx_Freeze again, which came back when another program in the package lacks the same DLL. Then I took 251 more releases from the same months. They have 126 errors and warnings, and I read 100 of them. One was wrong. A game made with Unreal Engine had two installers of the runtime next to each other, and the report said that nothing runs them, though the game offers to run the second one. All of this is fixed.

For version 0.3.13 I took 150 releases from the last week of December 2026. 36 have an error, all because of the Visual C++ runtime, and none of these was wrong. One of 32 warnings was, about a .NET program that has its DLLs inside in a zip. That is fixed. A second program found no missing DLL that the report did not have.

I compared the errors with a second list of Windows DLLs and a second program that reads the files. [PLAN.md](PLAN.md) has the details, and a comparison with two similar tools.

If you get an error for a program that does start on a new Windows, please open an issue with the report and a link to the release.

## Checked on a real Windows

Twenty-four small programs were started in a Windows Server container that has no Visual C++ runtime, and rsCleanPC looked at the same folders. They included a missing runtime, an old one, a debug build, a DLL in the wrong folder, a DLL for another processor, a DLL without a needed function and a DLL that passes its functions on to a missing one. Twelve ran, and rsCleanPC reported no error for them. Twelve did not, and it reported eleven of those. The last one is a program for Visual C++ 2008 without a manifest. It starts on no PC, so its author knows.

Seventeen small .NET programs were started there as well. Three asked for a .NET that the container does not have, six lacked a file that .NET needs to start, and one for .NET Framework lacked its own DLL. Those ten did not run. rsCleanPC had an error for the six and a warning for the other four. The remaining seven ran. Two of them lacked a DLL that they only need later, and that was a warning. Twenty-one more programs showed whether the advice in the reports helps, for OpenMP, C++/CLI, C++/CX, Java, a DLL that not every Windows has, the DLLs that the C++ runtime needs itself, and plugins in a folder of their own. The eight that follow it ran, and the other thirteen did not. For the plugins the report names two folders, because the right one depends on the program, and it does not notice when the runtime lies in the wrong one. Three programs for x64 used a DLL for x86. The one whose DLL has only data ran, the other two did not, and rsCleanPC says the same. You can repeat all of it with [windows.yml](.github/workflows/windows.yml).

The same workflow damages some of these programs, their DLLs and their settings in 53 ways, such as cutting them off or changing one number in the header. 39 of the results do not start, and rsCleanPC gives exit code 0 for none of them. One of the 14 that do start has a table full of zeros, and it is reported as damaged.

Eighteen small arm64 programs were started on Windows 11 for arm64, on a PC of GitHub from which the runtime had been taken away. Eleven did not run, and rsCleanPC reported an error for each of them and for none of the seven that did.

## Broken on purpose

To see what it misses, I took 58 programs from five packages on PyPI, each with the DLLs it needs, and broke one file at a time. A DLL was left out, moved to a subfolder, swapped for an x86 one, replaced by a text file, emptied or cut in half, lost a function, or needed the debug runtime. That made 3,887 broken packages. Version 0.1.1 missed 34 of them, all with a DLL cut in half. Version 0.1.2 finds all 3,887. It reports no errors for the 58 packages before they were broken. For 13 of them it warns that `qwindows.dll` is missing, which is true, because I had only copied the DLLs that the programs import.

Then I took files out of 100 releases from GitHub that had come out clean, one file at a time. A second program decided which files matter. Version 0.1.8 noticed all 412 DLLs that Windows loads for a program or for another DLL. It noticed none of the 125 files without which .NET does not start a program. Version 0.1.9 notices all of those. Five of the 100 have a program for .NET Framework that refers to DLLs of its own, 28 in all. Version 0.1.10 is the first to warn when one of them is missing, and it does so for all 28.

For version 0.3.12 I took 400 new releases and damaged one exe or DLL in each. When the file was empty or had only zeros, 0.3.11 still ended with exit code 0 for 142 of them, and 0.3.12 does for none. With zeros from some place to the end of the file it was 396, and it is 26 now. With the end cut off at any byte it was 67, and it is 11. In those 11, everything that Windows loads is still there, and only a signature or data for debuggers is missing. A hole of 64 KB in the middle was not noticed in 338 of 400 folders, and with 0.3.13 it is not in 299.

For version 0.3.15 I gave it files that are made to do harm: names that lead out of the folder or look like commands for GitHub, zips that claim or unpack to gigabytes, zips in zips, links in a circle, files that need each other without an end, and thousands of random changes. It never wrote, changed or started a file. But it could hang for minutes on some of these inputs or need several gigabytes of memory, one link in a circle stopped the whole check, and it ended with 0 when the disk was full and the report was lost. All of this is fixed. A package made for it can still take half a minute, and it says so when it gives up on one. If that ever fails, it stops itself with exit code 2 after ten minutes of processor time.

These are the kinds of mistakes it was written for, and four of the five packages from PyPI are versions of the same one. Do not read it as a promise for every program. The next section lists what it does not see.

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/divider-light.webp"><img width="100%" src="docs/images/art/divider-dark.webp" alt=""></picture>

## What it cannot tell you

<picture><source media="(prefers-color-scheme: light)" srcset="docs/images/art/limits-light.webp"><img align="right" width="110" src="docs/images/art/limits-dark.webp" alt=""></picture>

- A program can ask for a DLL by name while it is running. That name is not in the import table, so rsCleanPC does not see it. The exceptions are `qwindows.dll`, which Qt programs need to open a window, and the files of .NET programs described above.
- It does not check the native DLLs that .NET files call. When only a library of a .NET Framework program refers to a missing DLL, that is a line under "not checked" and no warning, because the program often never needs it. Nothing is said when the DLL is in some other folder of the package, or when the program seems to have DLLs packed inside. Listed as not checked are archives inside the package and installers made with MSI, Inno Setup or NSIS. Other installers, and programs that unpack DLLs from inside themselves, are checked like any program, without a word about what is in them.
- It does not know `DXSETUP.exe` and `dxwebsetup.exe`, Microsoft's installers of the old DirectX. If your package has one of them, use `--allow` for the DLLs it installs. Of about 18,100 zips with Windows files from GitHub, nine have one.
- What it knows about functions in the DLLs of Windows comes from nine versions, 1607, 1803 to 20H2, Server 2022 and Server 2025. For the versions between them it only says something when both neighbours agree, and nothing for Windows 10 1507 and 1511. The images of 1607, 1809 and the two Servers have later updates in them, so a PC without updates can lack a function that the report takes for granted. There is no such list for arm64.
- It does not notice a function that no version of Windows has, one that is imported by its number, or one in a DLL that programs are not normally linked with. A plugin that needs a newer Windows than the program gets no warning either.
- The list ends with Windows 11 25H2. According to Microsoft, 26H2 has [the same system files as 25H2](https://support.microsoft.com/help/5121794). 26H1, which only comes with some new arm64 PCs, is a different Windows and was not looked at.
- The list does not cover Windows Server or the N editions of Windows. For arm64 it is the list of x64 without 92 DLLs that arm64 does not have. That is less certain than the lists for x64 and x86.
- A zip file is read into memory as a whole, and its largest program is unpacked there. The most I measured was 3.4 GB, for zips of up to 2 GB.
- Other archives, such as `.7z` and `.tar.gz`, have to be unpacked first. An `.msi` inside a zip or a folder is not opened, so check it on its own.
- An `.msi` is read as if everything in it were installed. Conditions, such as a part only for some versions of Windows, are not looked at, and neither is what the installer adds to PATH or copies after the installation. Files in a `.cab` next to the `.msi` are listed as not read, with exit code 2. The most memory I measured was 2 GB, for an `.msi` of 292 MB.
- A program can change where Windows looks for DLLs before it starts another one. rsCleanPC knows that only for PyInstaller and cx_Freeze. With other launchers, such as those of `jpackage`, a program that starts can get an error about a DLL in another folder. Use `--skip` or `--allow` there.
- In a folder, links to files are followed and links to other folders are not. The report does not mention those.
- Damage in the middle of a file is only noticed in a zip, which has a checksum for each file, in NSIS installers, and in `vc_redist` and the runtime DLLs, because those are signed. In a folder, a hole in another program is only noticed when it is in the code, has at least 4,096 zeros and the header has a checksum, which most programs lack. Of files that are neither programs nor settings only the first two bytes are read, so a damaged picture or data file is not noticed even in a zip.
- It keeps up to about 1 GB of what it reads about the files, and settings files of up to 16 MB. What is beyond that counts as not read, with exit code 2. None of 1,350 real releases came near it. There is a similar limit for programs in a zip that unpack to more than twenty times their size: all together may have about 500 MB beyond that.
- Zip files with encryption or a compression other than deflate and Deflate64 cannot be read. It says so and exits with 2.

If you already link the runtime into your program, you will rarely see an error here.

## Where the list of DLLs comes from

It has 3,931 names, taken from [Winbindex](https://github.com/m417z/winbindex), which indexes Microsoft's own install images from Windows 10 1507 to Windows 11 25H2. The names of the 344 .NET DLLs in Windows come from Microsoft's container image of Windows 10 20H2 and its reference assemblies. It also knows 4,527 functions that some versions of Windows have and others do not. They were read from the DLLs in Microsoft's container images. [PLAN.md](PLAN.md) describes how the lists and the rules were tested.

[CHANGELOG.md](CHANGELOG.md) says what changed in each version.

GPL-3.0-or-later. [NOTICE](NOTICE) names the sources and the additional terms.
