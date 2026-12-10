# Build OpenHW on Windows x64

## Requirements

- Windows 10 or 11 and Visual Studio 2022 or 2026 with **Desktop development with C++**, MSVC x64 tools, and a Windows SDK.
- CMake 3.25 or newer and Git.
- Access to the dependency downloads used by the bootstrap. The build uses vcpkg for SDL2, FFmpeg and the DirectX Shader Compiler. The bootstrap also prepares the vendor SDKs used by the Windows renderers. CMake fetches the pinned Vulkan headers, volk and SPIR-V headers for the native Vulkan build.

## Configure, build and test

From the repository root in Developer PowerShell:

```powershell
.\Windows\bootstrap.ps1
.\Windows\build.ps1 -Configuration Release
```

The build script detects the Visual Studio generator, builds the x64 target and runs CTest. It writes `HomeworldModern.exe` to `out/build/windows-x64/Release`. Use `-Configuration Debug` for a Debug build and `-ShowWarnings` for the full compiler output.

The bootstrap sets up a shared vcpkg checkout. Use `-VcpkgRoot` and `-VcpkgInstalledRoot` as appropriate for your dependency layout. Keep vcpkg and its installation tree in paths without spaces for FFmpeg. To build a specifically configured variant, use the matching CMake options:

| Option | Purpose |
| --- | --- |
| `HW_ENABLE_VULKAN` | Include the native Vulkan renderer. Defaults to enabled on Windows. |
| `HW_ENABLE_DIAGNOSTICS` | Compile diagnostics, captures and crash reporting. |
| `HW_ENABLE_LIVE_MAP_AUTHORING` | Include live map and lighting authoring for offline play. |

Rebuild an existing Release configuration with:

```powershell
cmake --build .\out\build\windows-x64 --config Release --parallel
ctest --test-dir .\out\build\windows-x64 -C Release --output-on-failure
```

## Local testing and deployment

Use data from your own Homeworld installation. For a representative public setup, use the [installer factory](../BUILD_INSTALLER.md) to prepare the complete runtime, imported game data and both Launcher targets. A loose developer build can bind an owned Homeworld 1 Classic installation using its first-run picker. The optional Cataclysm player data path is selected from the installed Launcher.

Build game changes separately with diagnostics **OFF** and **ON** for the two installed executables. Keep the source revision identical, compare the installed SHA-256 hashes with their corresponding builds, and check the Launcher targets. See [publication and runtime audits](../docs/RELEASING.md) for release testing.

For a native memory error, use `-Sanitize` with the Visual Studio AddressSanitizer component installed. `Windows/run-with-log.ps1` can capture developer-build output. For an ordinary player report, see [diagnostics](../docs/USER_GUIDE.md#report-a-problem).
