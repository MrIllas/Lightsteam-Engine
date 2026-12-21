# Vulkan rendering and validation

The Windows x64 editor uses SDL3 for the window and surface, Vulkan for all rendering, VMA for GPU memory and Dear ImGui's Vulkan backend for docking and editor images. The backend requests Vulkan 1.3 and selects a device with dynamic rendering, a swapchain and a queue that supports graphics and presentation. It prefers a discrete GPU. The version in the About window is the selected device's API version.

## Build and run

In a Visual Studio 2026 developer shell with v145 and ATL, run the following from the repository root.

```powershell
msbuild LightsteamEngine.sln /m /t:Rebuild /p:Configuration=Release /p:Platform=x64
.\Run-x64.bat
```

The [dependency list](../Source/External/X64-DEPENDENCIES.md) describes the checked-in headers, import libraries and runtime DLLs. The system graphics driver supplies `vulkan-1.dll`. The app uses `Output/dev` as its working directory and writes generated asset metadata and library caches there during normal operation.

## Automated checks

Install the Khronos validation layer from the Windows Vulkan SDK. After a Release build, run the script from PowerShell.

```powershell
.\Validate-Vulkan.ps1
```

Pass `-LayerPath 'C:\path\to\VulkanSDK\Bin'` to use an unpacked SDK. The script enables synchronization validation, restores the original environment when finished and leaves its logs and test assets in a new `Output/bin/Release/x64/VulkanTest-*` directory. It only reads the project's original assets. Each run has its own generated metadata and library.

| Check | Coverage |
| --- | --- |
| `--vulkan-test` | Loader, GLSL compilation, reflection, swapchain, resize, VSync, GPU memory, RGBA readback, depth and culling, camera isolation, empty frames, descriptor rollover, ImGui cap controls, shader cache recovery and hot reload |
| `--vulkan-smoke` | Full editor startup, cold import of BakerHouse, DDS, material and five shader assets, resize and shutdown after 20 updates |
| `--vulkan-scene` | Loads a scene built from the imported model, binds a shader and texture, draws normals and a camera frustum, then checks the Scene and Game images for pixel variation |
| Legacy cache | Replaces one cache in the disposable project with an obsolete binary, then repeats the scene check with wireframe, VSync and different depth and culling settings |

The GPU tests compare specific pixel values for deterministic triangles. The full editor tests check for nonblank camera output and validation errors. Review detailed appearance, picking, gizmos and drag-and-drop interactively when changing those features. For a regular editor session with validation, set `LIGHTSTEAM_VK_VALIDATION=1` before launching it.

## Shader and material compatibility

Keep both GLSL stages in the same shader asset under `VERTEX_PROGRAM` and `FRAGMENT_PROGRAM`. The importer preprocesses each stage, translates legacy `texture2D` calls, assigns varying locations by name and converts the MathGeoLib clip depth to Vulkan's range. Vertex locations 0, 1 and 2 correspond to position, normal and UV. Use individual material uniforms of type `bool`, `int`, `uint`, `float`, `double`, `vec2`, `vec3`, `vec4`, `mat4` or `sampler2D`. The importer builds a shared std140 block and separate sampled-image bindings. Arrays, author-defined resource blocks and additional vertex formats are outside this interface. Double precision and wireframe depend on device features.

The library stores both SPIR-V stages, the source and reflected layout in an `LSV1` cache. Existing driver binaries are rebuilt from source. Material values are matched by uniform name and type. During editing, a compile error leaves the previous live pipeline in place. Save the corrected source to try again.

## Frame rate and pacing

In **Configuration -> Application**, turn **Cap FPS** on to limit the editor to 1-240 FPS. Turning it off disables the slider and retains the selected value. **Configuration -> Rendering -> VSync** is independent. A display, compositor or driver can still govern presentation with the limiter off. The frame-time graph uses milliseconds and the FPS scale expands for uncapped results.

The editor persists both settings as `<FpsCap value="180" enabled="true" />` in the Application section of the project's config. Existing files without `enabled` keep their previous cap. The limiter uses absolute nanosecond deadlines and [SDL_DelayPrecise](https://wiki.libsdl.org/SDL3/SDL_DelayPrecise). After a long stall it resets the deadline to avoid catch-up bursts. Game time and shader animations use the elapsed frame interval including presentation and pacing.

## Reproducing the benchmark

From PowerShell after building Release x64, run the following command.

```powershell
.\Benchmark-Vulkan.ps1 -Runs 3
```

The script uses a disposable copy of `Output/dev`, a hidden 1920x1057 window and VSync off. Pass `-Project` to benchmark a different working directory or `-Executable` to use another compatible build. Use `-Validate` with the SDK layers available to diagnose synchronization separately. Validation adds overhead, so timed runs leave it disabled.

Each case starts a new process and warms up for 90 frames. The benchmark drains pending GPU work at both measurement boundaries and fails if any measured frames are dropped. Results are saved in `Output/bin/Release/x64/Benchmark-*/frames.csv`. The P99 column is the 99th percentile of the measured frame intervals. Lower values mean fewer long frames.

- `--vulkan-benchmark` measures 240 frames including acquisition and presentation at the configured cap. The script runs with a limit of 180 and then uncapped.
- `--vulkan-benchmark-render` measures 720 frames including scene rendering and the final ImGui pass into GPU images, bypassing display acquisition and presentation. The script runs uncapped and at limits of 180 and 240. This isolates rendering throughput and pacing. These FPS values do not measure displayed frames.

See the [before and after measurements](Vulkan-performance.md) for the test machine and results.

## Implementation notes

The renderer keeps [two frames in flight](https://docs.vulkan.org/tutorial/latest/03_Drawing_a_triangle/03_Drawing/03_Frames_in_flight.html). Each slot has a command pool, a fence, a semaphore for image acquisition, camera color and depth images, descriptor pools and uniform buffers. Resources referenced by submitted draws or UI images stay alive until the slot fence completes. [Presentation semaphores](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html) follow swapchain images. Detached viewports submit to the same queue and share a fence at the end of their work. Resize and shutdown can still drain the device.

Uploads are recorded in a transfer command buffer and submitted with the next frame. Synchronous test readbacks use a dedicated fence. The backend batches uniform flushes, skips redundant pipeline binds and uses [stage-specific barriers](https://docs.vulkan.org/samples/latest/samples/performance/pipeline_barriers/README.html). These choices also follow [NVIDIA's Vulkan performance guidance](https://developer.nvidia.com/blog/vulkan-dos-donts/). For an empty camera, each target clears once after its last draw and retains that image until new content appears.

VSync requests FIFO with an extra image where supported. With VSync disabled, the backend prefers mailbox presentation, with immediate and FIFO fallbacks. The two-image mailbox request gave more consistent frame times than three on the test machine. The driver determines the final image count. The viewport and UV convention preserve the existing camera orientation.

The migration was split into the following build and test checkpoints.

| Phase | Checkpoint |
| --- | --- |
| 7 | Loader, shaderc and SPIRV-Reflect |
| 8 | Renderer handles and existing material type tags |
| 9 | Vulkan instance, device, memory allocator and validation |
| 10 | Swapchain, synchronization, resize and VSync |
| 11 | Mesh uploads and retirement |
| 12 | Texture uploads and pixel readback |
| 13 | Combined GLSL compilation and reflection |
| 14 | Graphics pipelines and per-draw descriptors |
| 15 | Indexed geometry, depth, culling and material sampling |
| 16 | Independent resizable Scene and Game targets |
| 17 | SDL3, ImGui, editor windows and engine integration |
| 18 | Material compatibility, cache migration and shader hot reload |
| 19 | Removal of the legacy backend, deployment and full editor regression checks |
