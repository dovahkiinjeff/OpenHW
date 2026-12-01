# OpenHW 1.4

OpenHW 1.4 reduces the CPU work of drawing large fleets and expands early Cataclysm campaign support.

## Fleet rendering

- Repeated opaque hulls use Direct3D 12 instancing. The shared hull recorder reuses mesh transforms and cached material runs across ship models in Homeworld and Cataclysm.
- Direct3D 12 prefers Shader Model 6.9 on supported systems and falls back to 6.6 or the compatibility shaders as needed.
- Diagnostics logs now show separate CPU timings for hull recording, ship poses, effects, raster replay, and render-worker waits.

## Cataclysm

- Added experimental Mission 3 support with the authored map and lighting. The mission callbacks require a compatible executable from your own Cataclysm or Homeworld: Emergence installation. Campaign support is still in progress.
- The Down23 changes restore the opening prologue and cinematic cues, improve the opening resource fields and Taiidan flyby, and limit production orders to the player’s ships. They also restore the Hangar Module name and limit, sensor coverage rules, and docking, retiring, and construction acknowledgements. Thanks to Down23 for the playtest and report.
- Updated Somtaaw and Recon surface materials. Cataclysm Remastered assets are by **Herocrafter1987**.

Existing players can use **Update now** in OpenHW Launcher. New players can download the complete 1.4 installer and set up in a new folder. Setup imports retail data from an owned Homeworld Remastered Collection.

[Download OpenHW](https://openhw.tech/#/download)
