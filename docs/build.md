# Build Guide

AntEngine uses CMake and C++20.

## Windows MSVC Debug

Open a PowerShell session and enter the Visual Studio developer shell from
`D:\VS2026`:

```powershell
& 'D:\VS2026\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64
```

Configure, build, and test:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Run Sandbox:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe
```

Expected Sandbox output:

```text
AntEngine 0.1.0
Vector3 dot: 32
```

## Build Output

CMake writes generated files to:

```text
out/build/windows-msvc-debug
```

The generated output directory is intentionally ignored by Git.
