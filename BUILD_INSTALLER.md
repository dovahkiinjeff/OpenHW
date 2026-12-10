# Build the OpenHW Windows installer

Players can download the complete installer from the [official download page](https://openhw.tech/#/download). Use these instructions to build a package from source.

## Build from source

Use the x64 Windows tools in the [build guide](Windows/BUILD_MODERN.md) and a Python version that satisfies [the packaging requirements](Windows/release-python-requirements.txt). Start from a clean checkout of the release source.

```powershell
.\Windows\build-release.ps1 -Python python
```

The script reads the version from `updates/stable.json` unless you supply `-ReleaseVersion`. The default output is `out/distribution`. Use `-OutputDirectory` for the installer and audit output and `-SourceDirectory` for the separate source export. Vcpkg paths must be free of spaces for FFmpeg. Use `-VcpkgRoot` and `-VcpkgInstalledRoot` to supply alternate locations.

The factory builds the normal game with diagnostics disabled and the diagnostics game with them enabled. It runs the test suites, packages Launcher/Updater and the import tools, stages reviewed release content, exports the source, and creates `OpenHW-Setup.exe`. Use the [publication guide](docs/RELEASING.md) for the full clean-install, upgrade and campaign audits.

## Fresh installation and disk space

Run the installer in a new, writable OpenHW folder and select the owned Homeworld Remastered Collection when prompted. Setup builds derived files in OpenHW’s local staging area, checks the output, and removes successful temporary work. Allow room for both the installed content and the conversion workload. Installation size depends on release and source data. The [disk measurement report](docs/INSTALLER_DISK_MEASUREMENT_2026_11_14.md) is a historical comparison.

Test updates separately using Launcher and a supported upgrade fixture. Verify both game launch targets, the retail import, campaign files and shipped hashes before putting a build on the public channel. Keep player settings, saves, logs and credentials out of the package.
