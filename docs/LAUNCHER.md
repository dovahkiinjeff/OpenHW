# OpenHW Launcher

The current installer includes Launcher.exe and Updater.exe. Launcher manages the OpenHW installation in its own folder. Its **HW1** and **HWC** themes expose the same setup controls.

## Play and setup

- **Play OpenHW** starts the normal game. **Launch with diagnostics** starts OpenHW-Daignostics.exe, the full-logging build.
- **Graphics API** selects **DirectX 12** or experimental **Vulkan** for the next game launch.
- **Select Cata Data Path** opens the Windows folder picker. Select your owned Cataclysm or Homeworld: Emergence installation containing cataclysm.big. It supplies data for the Cataclysm campaign and Weapon Sandbox.
- **Update Now** appears when Launcher finds an update. Close the game, select the update, and wait for Launcher to reopen. [Updater and recovery](UPDATER.md)

The sidebar includes **Configuration**, **Mod Loadout**, and **Ship Systems**. Ctrl+S saves configuration.

## Settings

The searchable catalogue comes from the game's persisted settings table. It includes display, rendering, post-processing, audio, gameplay, keyboard shortcuts, player colors and skirmish settings. Color buttons open a color picker. Display changes take effect on the next game start. Borderless/windowed mode uses the refresh rate of the Windows desktop; the selected refresh rate applies to supported exclusive fullscreen modes.

Shift+F11 map/ship authoring, placed clouds, mission lighting files and other editor documents are not edited by the launcher. Use the existing in-game editors for them. Internal installation paths, device identifiers and save-format bookkeeping are not player settings.

The launcher preserves unknown settings, legacy text encoding and comments in `Homeworld.cfg`. It backs up changed files and refuses to overwrite a configuration changed since it was opened. When changing settings in another program, close and reopen the launcher first.

The game reports whether a requested graphics feature activates. [Graphics support](../documentation/GRAPHICS_FEATURE_STATUS.md)

## Keyboard and language

**Keyboard layout** offers Windows/automatic, physical US QWERTY, French AZERTY, German QWERTZ, Spanish, Italian and US Dvorak shortcuts. The in-game Keyboard page has the same selector. Number rows, control groups, modifiers and function keys remain stable. The game does not load/activate Windows keyboard layouts. Text entry continues to use the Windows layout.

Original text/subtitle resources are selectable in English, French, German, Spanish and Italian. Newly written OpenHW interface labels remain English. Missing classic translations fall back to English instead of failing the load.

The Steam Remastered Collection lists English full audio, with the other listed languages providing interface/subtitle support: [official language table](https://store.steampowered.com/app/244160/Homeworld_Remastered_Collection/). Do not assume another Steam text-language selection provides a voice dub.

**Import owned classic voice pack** accepts a localized Homeworld 1 Classic `Data` directory containing `Homeworld.big` and `HW_Comp.vce`. Specify the actual language of those files. Only the two speech lookup tables and the voice bank are imported; the whole game is not extracted. The import checks that all three files share a checksum. Complete installed packs appear in the voice-language list. No voice assets are downloaded or included with Launcher.exe. Incomplete/mismatched banks are not offered and the game safely retains its original audio.

## Mods

The **Mod Loadout** page uses the same `mods/load-order.txt` as the in-game Mod Manager. Double-click or use **Enable / disable** to toggle a mod. **Move up** and **Move down** change priority. **Later enabled entries override earlier entries.** Save or launch the game to apply your choices.

Newly discovered folders start disabled. Folders use the existing letters/digits/underscore/hyphen naming rules. The launcher does not modify mod payloads. Restart OpenHW after changing activation or order; live simulation/asset replacement is not supported. Conflicting mods are resolved file by file using the existing loader rules, not merged automatically.

## Shader cache

**Rebuild cache**, under Ship Systems, moves the game's local `Development/ShaderCache` into `Development/Backups/ShaderCache/<timestamp>`. The next game startup rebuilds it and can take longer. No GPU-driver or Windows cache is deleted. The launcher does not compile shaders while another game instance is running.

## Named Diagnostics folders

Open **Diagnostics** from the game main menu or **Ship Systems > Report an issue** in the Launcher. The main Launcher can remain open. Select an existing diagnostics name or choose **New diagnostics folder**. Enter your Homeworld/modding-community alias and a comment, then click **Save name + comment**. This creates a persistent private folder on openhw.tech; later saves update that same folder. The name is separate from campaign save files.

Click **Upload all new logs** to upload every log/crash dump under Development/Logs that has not already been acknowledged. There is no newest-file limit or manual file selection. Nested folders and duplicate basenames are supported. Large files are split into 32 MiB chunks and at most 60 chunks are sent per bounded batch. Changed files are eligible again; previously acknowledged chunks are skipped. If a batch fails, retry the upload: successful earlier batches remain recorded.

The folder identity, private upload credential, saved comment and content hashes are stored only in Development/Reports/profiles.json. Keep that file when moving an installation to preserve saved folders and upload history. No upload runs in the background during normal gameplay. Logs can contain local paths; reports are private to the OpenHW team.


## Build

Use the [Windows build and packaging workflow](../BUILD_INSTALLER.md) to produce Launcher with its private runtime and theme assets. The settings catalogue is generated by tools/generate_launcher_settings.py.
