# rsCleanPC

> The code execution cannot proceed because VCRUNTIME140.dll was not found. Reinstalling the program may fix this problem.

Your users get this message and you do not. Visual Studio put that file on your PC, and it is on the build server too, so the program starts everywhere you try it.

rsCleanPC reads a finished release, works out what Windows has to load before the program can start, and compares that with what a freshly installed Windows has. It reads the files without running them, so it also works on Linux.

```console
$ rscleanpc app-1.2.zip
error: the Visual C++ runtime is not in the package: vcruntime140.dll
  app.exe -> own.dll -> vcruntime140.dll
  Link it into the program (/MT, or crt-static in Rust), or ship these DLLs next to the exe.

2 files checked for Windows 10 22H2 and later: 1 error, 0 warnings
DLLs that a program loads by name while running cannot be seen here.
```

I tried it on 142 Windows zip releases, picked at random from the GitHub projects in Scoop's lists. In 28 of them a program needs the Visual C++ runtime and the package does not have it. For 24 of those, neither the README nor the files in the package mention it. Scoop has many command line tools, so other kinds of software may do better or worse.

## In a workflow

Put it after the step that makes the release:

```yaml
- uses: Revengesuzuki/rsCleanPC@v0.1.0
  with:
    path: dist/*.zip
```

| Input | Meaning |
|---|---|
| `path` | A folder or a zip file. With `*` it can match several, and each one is checked. |
| `windows` | The oldest Windows you support: `1809`, `22H2` (default), `11-24H2` and so on, back to `1507` |
| `allow` | DLLs your users install themselves, separated by spaces |
| `fail-on-warnings` | `true` makes warnings fail too |

The action builds rsCleanPC from source each time, so the runner needs CMake and a C++20 compiler. GitHub's Ubuntu and Windows runners have both.

## On your own computer

Take the program from a release, or build it with `cmake -S . -B build` and `cmake --build build --config Release`. There is nothing else to install.

```sh
rscleanpc dist/
rscleanpc --windows 1809 --allow vulkan-1.dll app.zip
```

It exits with 1 when it found an error. 2 means that something could not be read, or that there was nothing to check, and a build should stop for that as well. 0 means no errors were found in what it could check.

## What counts as an error

A program in the package will not start because

- a DLL is neither in the package nor part of Windows
- it is a debug build, which needs DLLs that only Visual Studio installs
- the DLL is there but in a folder where Windows does not look
- the DLL is there but lacks a function that is imported from it
- the DLL is there but built for another processor

You get a warning when the package alone does not settle it, or when the program starts and something may break later. Examples are a DLL that lies next to a different program of the package, a plugin with a missing DLL, a runtime older than the compiler that built the files, and a DLL that only some versions of Windows have. A `vc_redist` installer in the package is a warning too, because nothing in the package shows that anyone runs it.

If the package has no exe, it is treated as a library, and every DLL in it has to load.

## Checked on a real Windows

Ten small programs were started in a Windows Server container that has no Visual C++ runtime, and rsCleanPC looked at the same ten folders. They included a missing runtime, a debug build, a DLL in the wrong folder and a DLL without a needed function. rsCleanPC reported an error for each of the five that did not start and for none of the five that did. You can repeat it with [windows.yml](.github/workflows/windows.yml).

## What it cannot tell you

- A program can ask for a DLL by name while it is running. That name is not in the import table, so rsCleanPC does not see it.
- .NET files that call native DLLs are listed as not checked. So are arm64 files, and whatever is inside installers and nested archives.
- It knows which DLLs Windows has. It does not check whether your oldest Windows has every function you call in them.
- The list does not cover Windows Server or the N editions of Windows.
- Zip files with encryption or a compression other than deflate cannot be read. It says so and exits with 2.

If you already link the runtime into your program, you will rarely see an error here.

## Where the list of DLLs comes from

It has 3,931 names, taken from [Winbindex](https://github.com/m417z/winbindex), which indexes Microsoft's own install images from Windows 10 1507 to Windows 11 25H2. [PLAN.md](PLAN.md) describes how the list and the rules were tested.

GPL-3.0-or-later. [NOTICE](NOTICE) names the sources and the additional terms.
