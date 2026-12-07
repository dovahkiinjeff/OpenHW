# OpenHW 1.4.7.5

## Launcher

- Choose **DirectX 12** or **Vulkan** under **Graphics API** on the Launcher home screen in either the HW1 or HWC theme. The choice applies the next time you start the game, including when you launch with diagnostics.

## Rendering

- Added an **experimental** native Vulkan renderer. DirectX 12 remains the default. Vulkan loads material textures when needed and shares them across rendering passes to reduce graphics memory use.
- Corrected camera jitter and temporal history for DLSS and DLAA in DirectX 12, and corrected DLSS, DLAA, and XeSS jitter on the applicable Vulkan and DirectX paths.
- Fixed a DirectX 12 graphics-memory retention issue in ray tracing. The compositor does less repeated work, and diagnostics now provide more detail on long frames and GPU memory use.

Targeted offscreen checks passed. In-mission FPS and image quality gains have yet to be measured.

Use **Update Now** in Launcher for existing installations. A complete installer is available for new players.
