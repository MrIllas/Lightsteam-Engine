# Rendering internals

How the Vulkan renderer works. To write shaders, read [Shaders](../Resources/Docs/Assets/Shaders.md) instead.

| File | Role |
| --- | --- |
| `ModuleRenderer3D` | Collects meshes and lights, and draws each camera |
| `CameraRendering.cpp` | Camera stacks, skyboxes and Render Textures |
| `ForwardPass` | Draws the sky, visibility, opaque surfaces, screen effects, decals, fog and transparency for a view |
| `RenderPipeline` | The steps that differ between rendering pipelines |
| [Forward3D](../Source/Pipelines/Shared/Forward3D.cpp) | Exposure and post processing for both full-resolution pipelines |
| [RasterizedPipeline](../Source/Pipelines/Rasterized/RasterizedPipeline.cpp) | Forward+ with the selected 3D quality settings |
| [RayTracingPipeline](../Source/Pipelines/RayTracing/RayTracingPipeline.cpp) | Forward+ with optional Vulkan ray queries and per-camera ray history |
| `PolyxPipeline`, `PolyxGrid`, `TexelSplatting` | Pixel grid, held poses, wall reveal and the static texel probe |
| `UIRenderer` | Draws the game UI |
| `Graphics` | Vulkan device, resources, pipelines and frames |
| `Presentation` | Swapchains of the main window and separate editor windows |
| `ShaderCompiler`, `ShaderFormat` | HLSL to SPIR-V, and the `.lssbin` file |
| `ImGuiVulkanUtilities` | Connects ImGui's Vulkan backend to the engine |

Call the renderer on the engine thread only.

`Renderer::Collect` reserves skinned draws in scene order. It resolves animators and releases expired GPU objects on the engine thread. For at least 64 skinned meshes, workers read the resolved poses and update each mesh's own joint data and local bounds. The engine thread joins the workers before consulting cached world transforms, culling or issuing GPU commands. Individual draws for isolated captures still use the pose supplied by the caller.

## Render pipelines

Rasterized and Ray-tracing use the Forward+ pass. Ray-tracing adds Vulkan ray queries when supported. Polyx uses the same scene collection, culling, lights, shadow atlas, materials and backend with its own view mapping and presentation. All game cameras use the project pipeline. The editor uses a full-resolution Rasterized Scene view in Polyx projects.

| Step | Rasterized and Ray-tracing | Polyx |
| --- | --- | --- |
| `Samples` | The requested MSAA, or 1 with FXAA | 1 |
| `PlanPost` | Applies photographic exposure | Removes the effects that `PostEffects` marks as unsupported |
| `SharesGrid` | Yes. An overlay draws into the grid of the camera below it | No |
| `MapView` | Fills the output | Fits the pixel grid, snaps orthographic cameras and pads the raster |
| `PrepareScene` | Uses the shared scene | Copies the scene to snap groups, hold poses and mark walls |
| `AddSources` | Nothing | Adds static meshes that the probe sees outside the lens |
| `VisualWorld`, `VisualPoint` | Keep the simulated transform | Move meshes, attached lights, world canvases and particles to the pixel grid |
| `DescribeView` | Nothing | Sends the screen position of reveal targets |
| `Draw` | Draws the scene | Reprojects the probe when enabled, then draws the scene |
| `CutsHoles` | No | Yes while walls fade, which selects masked ink |
| `PreparePost` | Applies the physical lens and smooths edges after tone mapping | Aligns dithering to the world grid |

### Working on a pipeline

Keep pipeline-specific draw code, shader sources, and settings under its folder in [Source/Pipelines](../Source/Pipelines). The Rasterized and Ray-tracing panels share the Forward+ quality controls in `Shared`. Changes to `ForwardPass`, `RenderPipeline` or the shared material library can affect all three pipelines. Check each player when changing those interfaces.

`LightingFor` tells Forward+ whether an extra lighting pass needs depth or surface data. Ray-tracing requests surface data for reflections and depth for shadows or diffuse GI. Forward+ reuses the same prepass for ambient occlusion and contact shadows. When ray queries are unavailable, Ray-tracing requests neither and continues with Forward+ lighting.

Each camera owns its histories. Only Polyx uses the [texel probe and eye capture](../Source/Pipelines/Polyx/GraphicsProbe.inl). The editor preserves Polyx camera and mesh settings across project pipeline changes. Rasterized and Ray-tracing exports omit those fields, the capture passes and the private `Lightsteam/TexelSplat` shader. Material authors can use their regular forward shaders in all three pipelines.

The editor compiles shared material programs. During export, `ShaderCompiler::CompileForPlayer` specializes both built-ins and project shaders for the destination pipeline. Each target has its own cache key. Only Ray-tracing samples the [ray result buffer](../Resources/Packages/Rendering/RayTracing/Rays.hlsl) and only Polyx compiles [wall reveal](../Resources/Packages/Rendering/Polyx/WallReveal.hlsl) into generated surface passes. The view and object buffer layouts stay the same for every pipeline.

A camera that cannot share its depth or destination with a stack can use a native-resolution grid. The view stays in the project pipeline. C# reports the constraint through `Camera.StandardStackFallback`.

## Shared profiles and full-screen passes

[PostEffects.cpp](../Source/PostEffects.cpp) defines every built-in effect once: its name, fields, ranges, starting value and Polyx support. The editor window, the asset format, C# and Ember all read this table. To add an effect, add its entry there, its values to `PostSettings`, its math to `Resolve.shader` and its class to [PostProcessing.cs](../Managed/Lightsteam/PostProcessing.cs).

`CameraAsset` imports the `.renderprofile` asset linked from the scene root, or the project default when the scene has none. `PostProfile::Collect` turns it into `RenderScene::effects` once per frame. The Scene view removes the effects hidden in its toolbar from its own copy. A camera only decides whether it draws the effects. See [Post-Processing](../Resources/Docs/Editor/Post-Processing.md).

`PlanStack` groups the cameras that share a layer, and the effects run after the last one that has them on. When a camera without effects follows, the layer is resolved, reopened and drawn into again.

The renderer includes each effect's texture inputs when scheduling camera feeds. Effects alternate between two per-flight color images. The original depth image stays readable through the chain. The final resolve handles ink, optional color reduction and presentation. When materials run after grading, the resolve writes to `finalPass` instead, the materials read that picture, and a plain copy puts color and depth into the output. Both modes support a palette or a per-channel level count. Dithering uses a 4 × 4 Bayer pattern indexed by the logical raster. A snapped camera adds a grid offset so the pattern follows the world. A second full-screen effect allocates a second target. A camera without material effects skips both.

The texture importer can bake BC1 RGB or BC3 RGBA chains. `BlockCompression` validates the DDS layout and provides the CPU decode path. Graphics checks BC support, the UNORM and sRGB views, format limits, filtering and mip count. The upload uses tightly packed blocks, including the final partial blocks at small mips. Unsupported hardware uses the same quantized data expanded on the CPU. The player ships with both paths.

## Requirements

The device needs Vulkan 1.3 with dynamic rendering, RGBA8 images in UNORM and sRGB with linear filtering and blending, and a D32 float depth buffer. One queue must support graphics and presentation. The window needs at least two images in RGBA8 or BGRA8. The player also needs blit support.

## Drawing a frame

`ModuleRenderer3D::PostUpdate` draws in this order:

1. Collect active meshes, lights and shadow requests.
2. Lay out canvases for the game UI.
3. The Scene view of the editor, with its gizmos.
4. Update due Render Textures, including texture canvases and overlays. Cameras that see each other's images publish them together, so all of them sample the previous ones.
5. The screen cameras, ordered by depth.
6. Game gizmos, with the main camera.
7. The other canvases, with Overlay last.

Each camera resolves the scene’s [Lighting asset](../Resources/Docs/Editor/Lighting.md) on a temporary view. The camera may override the environment. The editor borrows the main camera’s presentation while retaining its own lens, transform and picking. Scene captures exclude editor overlays. A camera clears its viewport, draws its skybox when requested and culls geometry by layer and frustum.

Opaque surfaces use the same Forward+ light lists as transparent ones. Projected decals shade receiver geometry with its lighting and baked data. For custom vertex displacement the fallback reconstructs the surface from readable depth. The transparent queue orders mesh centers and individual billboards by layer, order and camera-space depth. Consecutive compatible particles can share a batch.

Lighting and blending are linear. The camera image is RGBA8 and converts to sRGB on writing. Color textures are read as sRGB and data textures as linear values. A camera with effects uses an intermediate RGBA16F image when supported. The resolve crops the logical image, applies the grade and copies depth for world-space UI on devices with sampleable D32 depth. Screen UI follows the camera effects.

Rasterized and Ray-tracing views follow [project quality](../Resources/Docs/Editor/Project-Settings.md#standard-3d-quality). The scaled raster and output viewport are distinct. Standard scaling filters premultiplied RGBA. Polyx samples the logical grid. An empty Preserve overlay can leave the preceding layer intact. A depth clear still participates in composition. Grading operates on straight color and restores coverage before blending.

The built-in daylight panorama supplies the background, diffuse irradiance and rough reflections from the same linear samples. It is generated once on demand and released with the built-in textures. An assigned skybox wins. On hardware without a filterable half-float mip chain, the built-in sky falls back to clamped linear RGBA8.

With ambient occlusion enabled, opaque geometry draws a depth prepass with its coverage shader. Four to eight samples use half resolution on each axis when supported. Nine to sixteen samples evaluate at full resolution. The half-resolution pass reconstructs surface direction from depth and uses depth-aware filtering at edges. PBR takes the lower of material and screen-space visibility for indirect light. Direct light and emission stay independent.

Transparent materials request [opaque inputs](../Resources/Docs/Assets/Shaders.md#transparent-scene-inputs) through their reflected descriptor bindings. Soft billboards request depth when their fade distance is positive. After opaque draws the backend suspends rendering, copies the requested attachments for the viewport and resumes with load operations. Color and depth are resolved first for MSAA. The transparent queue reuses the opaque light grid. Copies and the prepass use per-frame-slot storage. Idle targets retire after their slot passes the fence without another use.

`LightClusters.cpp` projects conservative light bounds. The compute shader fills 16 depth slices per 16 × 16 screen tile. Perspective slices use logarithmic depth and orthographic slices use linear depth. Opaque and transparent surfaces use the same lists. A full cluster switches to the complete set of lights in view. Devices without compute use a shared direct list. The legacy HLSL API retains its 32-light uniform array.

`ShadowAtlas.cpp` packs up to 16 variable-resolution tiles per view for sun cascades, spot projections and six-face point shadows. Each camera keeps its own allocation history to reduce changes near the cutoff. The atlas image is reused after each view and is distinct per in-flight slot.

The renderer chooses at most two box-projected reflection maps per receiver. Changing pairs rebinds the view without rebuilding the light grid. A captured map excludes other local reflections. Equal-priority volumes blend in their overlap. Lightmaps use dedicated coordinates when necessary, including corner splits for baked seams. Skinned surfaces and uncovered mesh levels interpolate the diffuse probe grid per fragment.

MSAA uses a multisampled color image and a D32 depth image for the camera group. Each layer resolves color by averaging samples and takes sample zero for depth. It preserves both attachments when a shadow pass interrupts the layer. The effective count can be lower than the request when the device, format or available memory limits it.

Shadow passes have zero color attachments. Their fragment functions can discard fragments or export `SV_Depth`. Texel splatting renders a separate single-sample eye image with sampleable color and depth. Its forward draw includes participating meshes and uses the full scene for shadow casters. Each patch reads the current color at its projected center. Failed center or pixel depth checks leave the sample for conventional geometry. The selection pass uses a translated viewport, a 1 × 1 target and a dense 24-bit index. A readback is available after its submission fence completes. A later selection or scene change cancels stale editor picks.

When outlines need per-object styles, creases or fading walls, an independent layer can draw intact opaque coverage before shading. The optional RGBA16F image carries an octahedral world normal and two 11-bit chunks for the object index and ink mode. The resolve compares neighboring normals, IDs and intact depths, then checks the final depth before applying ink. Clear samples and holes in a fading wall cannot own a stroke. Cameras sharing a depth layer retain depth outlines and suppress them during wall reveal.

Radiance RGBE panoramas import into linear floating-point mip chains. The exported manifest records the required filterable RGBA16F dimensions and the RGBA8 storage extent of each generated Render Texture. The player checks those dimensions and workgroup limits against the device. OpenEXR import and HDR monitor output remain unsupported.

Optional automatic exposure measures the HDR layer before custom post effects. A single compute group bins 4,096 samples, trims the darkest and brightest 5% and adapts toward a middle gray of 0.18. Each camera keeps its previous exposure in one R32 float texel. The first frame after a reset uses the new measurement immediately.

In the editor, ImGui shows the camera image in a panel. The player copies it straight to the window.

## Shader data

| Descriptor set | Contents |
| --- | --- |
| 0 | View constants, cluster storage, shadow atlas, environment panorama, two local reflection maps, optional opaque color, scene depth and occlusion depth, and samplers |
| 1 | Material: values and textures. Shader globals are at binding 32. |
| 2 | Object transforms and settings or a batch of up to 64 instance records, plus the optional diffuse atlas and dedicated chart coordinates |

The reflection maps share the panorama sampler. Texture leases belong to the Skybox. An empty slot has zero intensity and a valid fallback binding. The renderer projects each reflection onto the inside of a world-space box and blends the primary volume over the secondary, then the global environment. The editor can [capture and filter](../Resources/Docs/API/Skybox.md#local-reflections) these panoramas. Runtime sampling uses the saved maps. [Diffuse bakes](../Resources/Docs/Assets/BakedLighting.md) supply irradiance divided by π per renderer or from the trilinear probe grid, with sky or ambient fallback.

A `.lssbin` file has the marker `LSV1` followed by CBOR data with the SPIR-V code, properties and render state. When you change this layout, raise the `contract` number in `Shader.cpp` so that old files are compiled again.

The package paths in `ShaderManager.cpp` select runtime shaders. The exporter includes the generated surface passes and generator kernels with the corresponding assets. The player checks material and instance buffer limits, the sampled image budget and generator support. `Grid`, `Outline` and `Debug` exist only in the editor. `Selection` ships in the player for meshes without a selection shader.

## Visual picking

The Scene viewport and scripted camera requests use [VisualPick](../Source/VisualPick.cpp). The camera maps the output pixel center through its final crop and draws a 1 × 1 target with a translated viewport. The draw uses the visible geometry, including pose and LOD, and writes a dense 24-bit index. Zero means no mesh. A four-byte transfer follows the draw. Polling only reads it once the corresponding submission has completed. A request stores object UUIDs so scene edits cannot leave dangling pointers.

The result describes mesh coverage for the requested camera. Separate screen UI, post-processing distortion and overlays from other cameras do not participate. Transparent meshes with no coverage test can still be selected. A shader with a custom selection pass should use `SelectionMask` to preserve ID encoding.

If a shader fails to compile, the last working version stays in use. Without one, objects use the magenta error shader.

## GPU kernels and pipeline data

Run the utility in [CompileSkinning.cpp](../Source/Tools/CompileSkinning.cpp) from the repository root with the bundled DXC DLL beside the executable. It regenerates the embedded skinning, cluster, exposure and ray tracing SPIR-V headers from their HLSL sources. Keep each source and generated header together when updating a kernel.

`PipelineCache.cpp` uses the Lightsteam Engine preference folder for driver data. It separates GPUs and driver versions, checks the header, UUID and checksum, and starts with an empty cache on a mismatch. A cache write failure leaves the renderer usable. A driver may return only a header and cache pipelines internally.

## Frames and presentation

Two frames can be in progress. Each has its own command buffer, fence and temporary memory. VMA allocates the memory.

A frame is skipped when the window is minimized, or when no image is available in time. The game continues in that case. An error while submitting stops rendering until the engine closes.

The finished image needs its semaphore until the presentation has ended, and the frame fence does not tell when that is. `Presentation.cpp` handles this in two ways:

- With the swapchain maintenance extension, each presentation has its own [fence](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainPresentFenceInfoKHR.html).
- Without it, old swapchains are kept until an image of a newer one comes back. After 16 unresolved swapchains, the engine stops with an error.

See [Swapchain recreation](https://docs.vulkan.org/samples/latest/samples/api/swapchain_recreation/README.html) by Khronos for the background.

If the image format of the window changes while the editor runs, a restart is needed.

## Updating ImGui

`ImGuiVulkanUtilities.cpp` compiles the unchanged Vulkan backend and replaces its window functions with those of `Presentation.cpp`. It uses a private type of the backend, because ImGui has no public way to create it. Check this file with every update, then run `--vulkan-window-test` with the [local test runner](Testing.md).

## Measuring performance

For the [two-camera comparison](RenderingValidation.md), run the [local test runner](Testing.md) in Release with `--rendering-showcase-benchmark` from a disposable working directory. This uses the packed test player.

The separate `--vulkan-benchmark` and `--vulkan-benchmark-render` modes need a prepared project. They warm up for 90 frames, then measure 240 frames on screen or 720 without presentation.

- Remove `LIGHTSTEAM_VK_VALIDATION` and `LIGHTSTEAM_RENDER_TRACE` before you measure.
- Repeat the runs and look at how much they vary before you call a difference an improvement.
- With tracing, results of the graphics card arrive some frames later. Match them by session and attempt number.

[Architecture](Architecture.md) · [Testing](Testing.md)
