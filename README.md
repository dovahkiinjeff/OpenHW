# OpenHW

OpenHW brings the original **Homeworld** campaign and gameplay to modern Windows PCs, with locally imported Homeworld Remastered assets, modern rendering, skirmish, online multiplayer and in-game modding tools. The in-development **Homeworld: Cataclysm** port is available through Mission 4.

[**Download OpenHW**](https://openhw.tech/#/download) · [Latest release notes and source](https://github.com/dovahkiinjeff/OpenHW/releases/latest) · [Report an issue](https://github.com/dovahkiinjeff/OpenHW/issues/new/choose)

## Install and play

1. Get the complete Windows x64 installer from the [official download page](https://openhw.tech/#/download). Run it in a new, writable OpenHW folder and point setup to your installed **Homeworld Remastered Collection**, including Homeworld 1 Classic. Setup builds OpenHW’s game data from your owned files.
2. Open `Launcher.exe` and choose **Play OpenHW**. Existing OpenHW players should use **Update Now** in Launcher. See the [installation and update guide](docs/USER_GUIDE.md#install-or-update) for details.
3. For **Cataclysm**, choose **Select Cata Data Path** on the Launcher home screen and select your owned Cataclysm or Homeworld: Emergence folder containing `cataclysm.big`. Mission scripting, original NPC behavior and presentation are still being restored. See the [campaign status](docs/LIMITATIONS.md#cataclysm).

## Graphics and game modes

- **DirectX 12** is the default. Choose **Vulkan** under **Graphics API** in Launcher to try the experimental native Vulkan renderer. The selection applies at the next launch. Ray tracing, upscaling and frame generation depend on the renderer, GPU and driver. [Graphics support](documentation/GRAPHICS_FEATURE_STATUS.md)
- **Skirmish and online multiplayer** support AI opponents. Online rooms use invite codes and a dedicated server. [Online multiplayer guide](docs/MULTIPLAYER_PREVIEW.md)
- **Modding** includes HOD ship and subsystem editing, a mod load order, parade formations, environment and lighting editors, and a Weapon Sandbox for both games. [Modding guide](docs/MODDING.md) · [Environment editing](docs/EDITING_GUIDE.md)

## Documentation

| If you want to | Start here |
| --- | --- |
| Set up OpenHW, find controls or report a crash | [Player guide](docs/USER_GUIDE.md) · [Launcher](docs/LAUNCHER.md) |
| Check supported features and known limits | [Graphics support](documentation/GRAPHICS_FEATURE_STATUS.md) · [Known limitations](docs/LIMITATIONS.md) |
| Build or contribute | [Windows build](Windows/BUILD_MODERN.md) · [Contributing](CONTRIBUTING.md) |
| Find technical references or older release notes | [Documentation index](documentation/README.md) · [Release and development archive](docs/archive/README.md) |

GitHub hosts source code and release notes. Windows installers and updates are distributed through [openhw.tech](https://openhw.tech/#/download). Retail game data comes from your own installation.

OpenHW is a non-commercial project based on Relic’s original Homeworld source. Cataclysm Remastered assets are by **Herocrafter1987**. See the [license](LICENSE.txt), [third-party notices](THIRD_PARTY_NOTICES.md) and [contributors](https://openhw.tech/#/contributors).
