# Play OpenHW

## Install or update

**New installation.** Download the complete Windows x64 installer from the [official download page](https://openhw.tech/#/download). Put it in a new, writable OpenHW folder separate from your retail games. Run setup and select your installed Homeworld Remastered Collection, including the Homeworld 1 Classic data. The installer imports the files it needs and installs Launcher beside the game. Allow space for the installed game and temporary conversion files. Setup logs are under Development/Logs.

**Existing installation.** Open Launcher and choose **Update Now** when offered. If the installation is too old for the normal update path, follow the recovery directions linked by Launcher or the official download page. [Updater and recovery](UPDATER.md)

Choose **Play OpenHW** for ordinary play or **Launch with diagnostics** when investigating a problem. OpenHW stores saves, settings, mods, exports and application logs in the installation folder.

## Play Cataclysm

Choose **Select Cata Data Path** on the Launcher home screen and select your owned Cataclysm or Homeworld: Emergence directory containing cataclysm.big. Launch OpenHW and select the Cataclysm campaign. The **HW1** and **HWC** Launcher themes change the look of Launcher. [Campaign progress and limitations](LIMITATIONS.md#cataclysm)

## Graphics and display

Choose **DirectX 12** or **Vulkan** under **Graphics API** in Launcher. DirectX 12 is the default and Vulkan is experimental. The selection applies on the next game launch. In-game Video settings control reconstruction, frame generation, lighting and effects. [Graphics support](../documentation/GRAPHICS_FEATURE_STATUS.md)

Windowed and borderless modes follow Windows desktop refresh. The in-game refresh setting applies to supported exclusive fullscreen modes. Check the active timing after applying changes. Use **Gameplay > Show FPS** to show the counter.

## Play with others

Use **Multiplayer** for local skirmish and online rooms. For online play, use a matching game build and gameplay data, then create a room or enter the host’s invite code. [Online multiplayer guide](MULTIPLAYER_PREVIEW.md)

## Fleet and formation controls

Ordinary double-click retains docking/support actions. Use **Shift+Ctrl+double-click** to add visible ships of that type to the selection. Press B with a build-capable carrier/mothership selected to open that ship's Build menu. Launch Manager lists eligible holds; drone frigates are not treated as carriers. Captured ships keep their identity and appropriate build/docking behavior. Player-controlled strike craft and corvettes can explicitly dock with the Karos Graveyard mission relay.

Select ships of **one type in a formation** to display Formation Spread. It changes spacing immediately, without requiring another move order. Center is the default layout, the tight end brings ships close, and the wide end doubles the default spread. Mixed-type selections do not show the slider. Main-view move orders no longer use the former short-range clamp, although the game still has a finite playable world.

Gameplay options include camera sensitivity, cursor scale, unlimited strike-craft fuel, orders while paused, ship weapon recoil, resource multiplier, ranks, mission-start launch behavior, FPS display, Mission Resource Scaling and Unlimited RUs. Mission Resource Scaling at 0% preserves vanilla adaptive population; 100% restores all authored starting resources. Intermediate values restore that fraction of the resources vanilla scaling would remove. This affects fresh mission generation; it does not replace resources already stored in a save. Resource Multiplier separately changes the RUs earned from harvesting. Larger populations, higher yields and the optional Starting Resource Fleet can each make a campaign easier.

Backspace cycles through the full HUD, compact Build/Research/Launch controls and hidden HUD. Tutorial and cinematic controls retain their own visibility rules. In Sensors, F focuses the selected ships and returns to the normal view; closing a manager opened in Sensors preserves the Sensors view.

Audio > Voice includes Battle Chatter Frequency, from 0% to 100%, alongside the separate Voice Chatter enable switch. The frequency changes how often eligible chatter is considered; speech priority and available voice channels still govern playback.

Fleet Identity offers hull base/stripe color, engine-emission override and player navigation-light controls. Fleet Control also contains Capture / Build All, Super Salvagers and Disable Unit Caps. Use these optional gameplay changes deliberately when playing the campaign.

## Ship control

Select one eligible player ship and click **COMMAND** or **PILOT**. Eligibility and available cockpit controls depend on ship class. Normal fleet command resumes on Esc.

### EVE Online-style command controls

COMMAND supplies target-based flight and weapon control:

| Input | Action |
| --- | --- |
| Ctrl+click | Lock a target |
| Q / W / E | Approach / orbit / keep range |
| Ctrl+Space | Stop |
| Double-click space | Fly in that direction |
| Right drag / wheel | Orbit camera / zoom |
| Ctrl+wheel; range buttons | Change requested range |
| Speed bar; + / - | Set speed limit |
| F1-F12 | Toggle weapons in the selected bank |
| Page Up / Page Down | Change weapon bank |
| Unlock / Cease Fire | Clear target / disable firing |
| Esc | Exit ship control |

### Direct piloting

PILOT supplies direct throttle and flight controls. The on-screen key legend changes with the camera mode and is the authority for the active mode.

| Input | External pilot action |
| --- | --- |
| W / S | Increase / decrease power |
| A / D | Turn left / right |
| Q / E | Strafe left / right |
| R / F | Ascend / descend |
| Space / left mouse | Fire |
| Right mouse | Recenter |
| Wheel; 1 / 2 | Zoom |
| C, when offered | Toggle fighter cockpit |
| Esc | Exit |

In cockpit mode the mouse steers, A/D roll, W accelerates, S brakes/reverses, right mouse provides free look and the wheel changes power. Health, speed and weapon readiness are shown in the pilot HUD.

### Wingleader control

**X and Claw formations support wing control through their wingleader.** Click/select the leader, then enter ship control. The WINGLEADER HUD indicates the wing and speed limit. This leads the formation; it is separate from adjusting its formation-spread slider.

## Editors and mods

Shift+F11 opens map/cloud authoring; Shift+F12 opens lighting. The main-menu Modding section contains ship editing, Mod Manager and military parade authoring. See [Editing Guide](EDITING_GUIDE.md) and [Modding Guide](MODDING.md). Ship-layout changes may require a fresh mission, not an existing save. Restart after changing active mods or priority.

## Named HOD mods

Use **Create Mod** in Mod Manager, or **Save to mod** in the integrated HOD editor. The mod lives under `mods/<name>/`. Enabled mods override matching game-data paths; later enabled entries have priority. Restart the game after changing a mod. Personal parade settings stay outside mods.

Open a game model, use **Quick Add subsystem** (or copy/paste) to mount a turret, position it, and choose **Save to mod**. The editor generates the ship definition, runtime material maps, weapon slots and hardpoints, and preserves the turret’s weapon-fire/event references. **Ship file**, **Events file**, and **Weapon file** open the associated mod files inside the editor. Events are presented as JSON and saved back to their binary game format.

## Report a problem

1. Launch with diagnostics, reproduce the problem, and note the mission, exact actions and time. For a rendering issue, include the graphics API, resolution, GPU and driver, ray tracing, upscaling and frame-generation settings.
2. Open **Diagnostics** in the main menu or **Ship Systems > Report an Issue** in Launcher. Select or create a private diagnostics folder, enter your community alias and a comment, then choose **Save name + comment**. Choose **Upload all new logs** to submit logs and crash dumps the server has yet to receive. Review Development/Logs before uploading since logs can include local paths.
3. File a [GitHub issue](https://github.com/dovahkiinjeff/OpenHW/issues/new/choose) with the reproduction details and your diagnostics folder alias. Keep retail archives, personal configuration and upload credentials private.
