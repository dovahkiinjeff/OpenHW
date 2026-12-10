# Renderer architecture and development status

OpenHW keeps the original gameplay simulation and records scene draws for the Windows renderer. DirectX 12 is the default. Native Vulkan consumes the shared draw recorder and uses its own device, queues, render targets, and presentation path. See [Graphics support](GRAPHICS_FEATURE_STATUS.md) for the options exposed to players.

Modern scene inputs include locally imported HOD models and materials, mission lighting, and optional ray-traced lighting. Temporal reconstruction uses scene color, depth and motion. The renderer composites the native-resolution UI separately from reconstructed scene color. Frame generation is a presentation feature with separate compatibility requirements.

## Validation and open work

- Test the real rendering backends, including scene rendering, shader compilation, resize and device or swapchain recreation. The source includes `renderer_smoke` and `vulkan_renderer_smoke` for targeted GPU checks.
- Use controlled captures to compare base-frame time, GPU passes and long frames. Record the GPU, driver, renderer, settings and scene. [Benchmark guide](../docs/BENCHMARK_MODE.md)
- Vulkan hardware coverage, temporal image quality and busy-mission performance require ongoing player verification. The release notes document shipped changes and their validation. [Latest release](https://github.com/dovahkiinjeff/OpenHW/releases/latest)
