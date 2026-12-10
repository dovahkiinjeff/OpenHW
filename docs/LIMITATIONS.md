# Known limitations

## Rendering and performance

- The public game targets Windows x64. DirectX 12 is the default. Native Vulkan is experimental, with compatibility and visual coverage still being verified across GPUs, drivers and missions.
- Ray tracing requires compatible hardware and drivers. Upscaling, frame generation and Ray Reconstruction depend on the selected API and SDK runtime. Check the actual status in Video settings. [Graphics options](../documentation/GRAPHICS_FEATURE_STATUS.md)
- GPU-memory headroom and frame time vary with the mission, output resolution, fleet size and graphics settings. Offscreen validation establishes specific rendering behavior. Whole-mission FPS and image quality require gameplay measurements.

## Cataclysm

The released campaign port reaches **Mission 4**. Use your own Cataclysm or Homeworld: Emergence installation. Later missions, the Support Modules construction path, and full original allied and enemy NPC behavior remain in development. Some ships, effects and cutscenes still have visual or behavioral discrepancies. [Cataclysm release details](https://github.com/dovahkiinjeff/OpenHW/releases/tag/v1.4.5)

## Multiplayer and modding

- Online multiplayer uses invite rooms. Players need matching game builds and gameplay data. See [online multiplayer](MULTIPLAYER_PREVIEW.md) for the limits on mods, reconnection and saves.
- Live map and lighting authoring is available in builds with the editor enabled, in single-player and local play. Online battles disable live map editing.
- Restart after changing the mod load order. Use a fresh mission to test changes to ship weapon counts or other data already serialized in an existing save.
- The HOD editor supports the operations described in the [modding guide](MODDING.md). Keep a copy of multi-file mods and authored scenes before replacing them.

## Reporting

Include the mission or mode, the action that triggers the issue, your build, GPU and driver, and the actual graphics mode shown in Video settings. [Send a diagnostic report](USER_GUIDE.md#report-a-problem)
