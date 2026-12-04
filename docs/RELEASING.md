# Publication policy

When the owner says "publish the update", complete this workflow:

- Publish a versioned update entry and release notes on the website and GitHub.
- GitHub release assets contain source code only, with source checksums if needed. Never attach compiled installers, game executables, Launcher.exe, Updater.exe or binary patches to GitHub.
- Upload compiled files to the OpenHW server under /srv/openhw-downloads/downloads/vVERSION/, verify size and SHA-256 before publishing metadata, then atomically enable the server update feed.
- The Launcher detects newer versions from https://openhw.tech/updates/stable.json. The GitHub updates/stable.json is a metadata fallback only; its download URLs must point to the server.
- Preserve supported existing-installation upgrade paths. Do not use a full installer over an existing game folder.
- Update the website server-download catalog alongside the release entry so downloads remain available even though GitHub hosts no compiled assets.
- Verify the live website, release entry, server assets and both metadata feeds before reporting success.
- Source-only publication is the standing default for all future releases unless the owner explicitly changes it.

## Verify files at the game’s load paths

Compare the release candidate with the current runnable installation. Include the effective authored map and lighting overrides in setup and the incremental patch. Keep private profiles, saves, logs and development outputs local. Setup regenerates HW1 lighting skies from the owned Classic archive, and the update feed must include `repair-mission-skies-v1` for installations that may be missing those files. Include the paired game executables and the current updater in the release.

Run `tools/audit_runtime_release.py` against the reference installation and the clean replay. Review the loose-file and game-archive differences for missing runtime inputs. The report includes deliberate differences such as the owner's settings and binaries from prior versions, and it accounts for loose files that a clean installation loads from its game archive.

Run `tools/audit_campaign_release.py` against the final setup and patch, proposed stable feed, a clean installation, and upgrade replays from the supported versions. Include at least one upgrade fixture with missing HW1 skies. The audit compares campaign files by checksum, checks the feed hashes against the exact packages, and verifies all sixteen HW1 lighting pairs at `Data/Missions`. For Cataclysm Mission 3 it also checks the three sky textures, star catalogue, and credits at the game’s load path.
