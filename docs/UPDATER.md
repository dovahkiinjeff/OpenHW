# OpenHW updates and recovery

## Update an existing installation

1. Close OpenHW if it is running and open `Launcher.exe` from the installation you want to update.
2. Choose **Update Now** when it appears. Launcher selects the update path for the installed version, downloads and verifies the required files, and hands installation to the updater.
3. Wait for Launcher to reopen and confirm the installed version. If the update fails, follow its **Retry** or **Return to Launcher** prompt. Logs and backups are stored under `Development` in the same installation.

An ordinary update preserves saves, settings, mods and authored content. Use the [official download page](https://openhw.tech/#/download) for fresh setup in a new folder or recovery directions for older installations. A very old installation may need the specific baseline or utility recovery described by the update feed before normal updates can resume.

## Distribution and verification

| Location | Purpose |
| --- | --- |
| [Official download page](https://openhw.tech/#/download) | Current complete Windows installer and recovery information |
| [Stable update feed](https://openhw.tech/updates/stable.json) | Supported update paths, download sizes and SHA-256 hashes |
| [GitHub fallback feed](../updates/stable.json) | Fallback metadata for the same hosted downloads |
| [Latest GitHub release](https://github.com/dovahkiinjeff/OpenHW/releases/latest) | Release notes and source |

Launcher and Updater verify the published hashes before applying downloaded files. The updater uses the install version and supported paths in the feed. Existing legacy packages remain part of release history. Use the current feed or recovery page when maintaining an older install. [Release engineering](RELEASING.md)
