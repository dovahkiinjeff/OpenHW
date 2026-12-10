# Graphics options and renderer support

Choose **Graphics API** on the Launcher home screen and start the game again. **DirectX 12** is the default. **Vulkan** uses a native renderer and is experimental. Both launch buttons use the saved selection.

| Feature | DirectX 12 | Native Vulkan |
| --- | --- | --- |
| Raster rendering and supported mission lighting | Default Windows renderer | Experimental |
| Ray-traced lighting | Compatible DXR GPU and driver | Compatible Vulkan ray-tracing GPU and driver |
| AMD FSR reconstruction | Available on supported adapters | Available on supported adapters |
| NVIDIA DLSS Super Resolution, DLAA and Ray Reconstruction | Supported RTX GPU, driver and applicable mode | Experimental on supported RTX GPU, driver and applicable mode |
| Intel XeSS Super Resolution | Available on supported adapters | Experimental on supported adapters |
| Frame generation | AMD FSR on supported configurations | AMD FSR on supported configurations |

The current presentation paths expose AMD FSR for frame generation. NVIDIA DLSS and Intel XeSS upscaling are separate from their vendors’ frame-generation features.

The in-game Video menu reports whether the requested feature activated. Support depends on the game’s renderer, driver and runtime as well as the GPU. Upscaling and frame generation are separate settings. Frame generation adds presented frames and leaves simulation timing unchanged.

Start with DirectX 12 when diagnosing a graphics issue. Compare the same mission, save and camera view at the same display resolution. Capture the selected API, upscaling and frame-generation status, and ray-tracing settings with the report. [Known limitations](../docs/LIMITATIONS.md) · [Diagnostics](../docs/USER_GUIDE.md#report-a-problem)
