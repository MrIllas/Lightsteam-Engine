# Rendering internals

How the Vulkan renderer works. To write shaders, read [Shaders](../Resources/Docs/Assets/Shaders.md) instead.

| File | Role |
| --- | --- |
| `ModuleRenderer3D` | Collects meshes and lights, and draws each camera |
| `CameraRendering.cpp` | Camera stacks, skyboxes and Render Textures |
| `UIRenderer` | Draws the game UI |
| `Graphics` | Vulkan device, resources, pipelines and frames |
| `Presentation` | Swapchains of the main window and separate editor windows |
| `ShaderCompiler`, `ShaderFormat` | HLSL to SPIR-V, and the `.lssbin` file |
| `ImGuiVulkanUtilities` | Connects ImGui's Vulkan backend to the engine |

Call the renderer on the engine thread only.

## Requirements

The device needs Vulkan 1.3 with dynamic rendering, RGBA8 images in UNORM and sRGB with linear filtering and blending, and a D32 float depth buffer. One queue must support graphics and presentation. The window needs at least two images in RGBA8 or BGRA8. The player also needs blit support.

## Drawing a frame

`ModuleRenderer3D::PostUpdate` draws in this order:

1. Collect the active meshes and the lights, up to 32.
2. Texture canvases of the game UI.
3. The Scene view of the editor, with its gizmos.
4. Render Textures that need an update. Cameras that see each other's images publish them together, so all of them sample the previous ones.
5. The screen cameras, ordered by depth.
6. Game gizmos, with the main camera.
7. The other canvases, with Overlay last.

Each camera clears its viewport, draws its skybox and removes the meshes outside its layers and frustum. It draws opaque meshes first, then blended meshes from far to near by the center of their bounds.

Lighting and blending are linear. The camera image is RGBA8 and converts to sRGB on writing. Color textures are read as sRGB, data textures as they are. There are no shadows.

In the editor, ImGui shows the camera image in a panel. The player copies it straight to the window.

## Shader data

| Descriptor set | Contents |
| --- | --- |
| 0 | View: camera, time and lights |
| 1 | Material: values and textures. Shader globals are at binding 32. |
| 2 | Object: transforms |

A `.lssbin` file has the marker `LSV1` followed by CBOR data with the SPIR-V code, properties and render state. When you change this layout, raise the `contract` number in `Shader.cpp` so that old files are compiled again.

`Lit`, `Unlit`, `Error`, `Gizmos`, `Skybox` and `UI` are part of every exported game. `Grid`, `Selection`, `Outline` and `Debug` exist only in the editor.

If a shader fails to compile, the last working version stays in use. Without one, objects use the magenta error shader.

## Frames and presentation

Two frames can be in progress. Each has its own command buffer, fence and temporary memory. VMA allocates the memory.

A frame is skipped when the window is minimized, or when no image is available in time. The game continues in that case. An error while submitting stops rendering until the engine closes.

The finished image needs its semaphore until the presentation has ended, and the frame fence does not tell when that is. `Presentation.cpp` handles this in two ways:

- With the swapchain maintenance extension, each presentation has its own [fence](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainPresentFenceInfoKHR.html).
- Without it, old swapchains are kept until an image of a newer one comes back. After 16 unresolved swapchains, the engine stops with an error.

See [Swapchain recreation](https://docs.vulkan.org/samples/latest/samples/api/swapchain_recreation/README.html) by Khronos for the background.

If the image format of the window changes while the editor runs, a restart is needed.

## Updating ImGui

`ImGuiVulkanUtilities.cpp` compiles the unchanged Vulkan backend and replaces its window functions with those of `Presentation.cpp`. It uses a private type of the backend, because ImGui has no public way to create it. Check this file with every update, then run `--vulkan-window-test`.

## Measuring performance

```powershell
python Tests/Rendering.py "$run\bin" "$run\timings" --reference "$run\checks" --timing-only --bench 3
```

[Testing](Testing.md#renderingpy) explains `$run`. A run warms up for 90 frames, then measures 240 frames on screen or 720 without presentation.

- Remove `LIGHTSTEAM_VK_VALIDATION` and `LIGHTSTEAM_RENDER_TRACE` before you measure.
- Repeat the runs and look at how much they vary before you call a difference an improvement.
- With tracing, results of the graphics card arrive some frames later. Match them by session and attempt number.

[Architecture](Architecture.md) · [Testing](Testing.md)
