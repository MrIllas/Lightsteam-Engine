# Rendering verification

Use **Project Manager → New Project → Include editable rendering showcase** to create an independent copy. Choose the project rendering profile in the same dialog. The default is Standard 3D. The sample contains a studio scene, a live Polyx portrait, a rig, material examples, two alternative perspective cameras and editable files under `Assets/Rendering`. The water material is available for a subdivided XZ surface.

Choose **Polyx** at creation to start with an orthographic main camera, 180 rows and Smooth Pan. Check for at least 2x scale in the camera Inspector before comparing smooth and stepped movement. The [Game guide](../Resources/Docs/Editor/Game.md#polyx) explains how to adjust the grid.

For a 12 Hz world with a continuously animated portrait, change the main camera to orthographic Polyx with 270 rows and a pose rate of 12. Set the portrait to Standard with a pose rate of 0. Playback speed, physics and animation events use the simulation clock. The benchmark sets these options for the comparison without saving them back to the project.

See the [shader manual](../Resources/Docs/Assets/Shaders.md), [camera API](../Resources/Docs/API/Camera.md), [renderer internals](Vulkan.md) and [test setup](Testing.md). The [roadmap](RenderingAndShadingPlan.md) includes future work. This page distinguishes the tested implementation from those proposals.

## How to reproduce

Build the [local test runner](Testing.md) in Release x64. Launch `LightsteamTests.exe` from an empty working directory with the option below. Each showcase run creates a fresh project. For the editor integration tests that import icons or meshes, use a disposable working directory containing copies of those files from the build's Resources folder.

| Option | Evidence |
| --- | --- |
| `--vulkan-test` | Read back GPU images and check coverage, lighting, camera composition, sampling, cache recovery, device limits and failed allocations. |
| `--vulkan-window-test` | Repeat with window resizing, minimize and restore. |
| `--polyx-pan-test` | Compare the Game panel's pixels during Play using a new Polyx project's default camera. Check smooth pan, stepped pan and fractional C# and Jolt motion against visible mesh edges. |
| `--rendering-showcase-export-test` | Import and reimport assets and run both loose and packed players. |
| `--api-test` | Exercise managed settings, renderer properties, camera feeds, picking, runtime overrides and game export. |
| `--rendering-showcase-benchmark` | Run an uncapped packed player with a fixed orthographic view and a live Standard portrait. |
| `--animation-render-benchmark` | Measure 720p character workloads separately from the studio. Check serial and parallel preparation after timing. |

Set `VK_LAYER_PATH` to the Khronos layer folder if needed. Enable `LIGHTSTEAM_VK_VALIDATION=1` and `VK_VALIDATION_VALIDATE_SYNC=1` for correctness checks. Remove both variables and `LIGHTSTEAM_RENDER_TRACE` for performance checks. The benchmark uses its own frame and presentation settings. Game defaults remain unchanged.

## Verification run

The Release x64 build completed with warnings in the existing logging and Assimp headers. All 16 checks below exited successfully. The separate crowd run with synchronization validation also passed. No Vulkan validation errors or synchronization hazards were reported.

| Group | Command-line checks |
| --- | --- |
| Vulkan | `--vulkan-test`, `--vulkan-window-test` |
| Player and API | `--rendering-showcase-export-test`, `--api-test` |
| Animation | `--animation-test`, `--animation-scene-test`, `--animation-export-test` |
| Editor | `--ui-test`, `--gizmos-test`, `--primitives-test`, `--inspector-test`, `--library-test --gpu`, `--history-test`, `--ember-test` |
| Scripting | `--script-test`, `--script-ui-test` |

These are the engine's built-in checks. They use isolated projects and include deliberate failure cases for shader diagnostics and recovery. The optional local Python rendering suite was unavailable. The measurements below use a separate run with validation disabled.

## Coverage by area

| Area | Implemented and exercised | Limits |
| --- | --- | --- |
| Camera composition | Versioned profile assets, per-view presets, viewport and crop mapping, ordered feed updates, compatible shared layers, up to eight shared full-screen effects and a camera material, UI after world composition | The custom effects run before grading. Other insertion points and a general pass graph debugger remain open. |
| Materials | PBR imports, UV sets, tangent frame, vertex colors, skinning, generated materials, renderer overrides, HLSL surface helpers, automatic companion passes, reload and export | A motion pass alone does not provide motion history. Handwritten shaders need matching custom coverage where a solid fallback would be wrong. Clear coat, anisotropy, subsurface scattering and parallax materials remain open. |
| Lighting | Forward+ local light lists for surfaces, overflow and device fallback, direct lighting, directional cascades, point and spot shadows, panorama lighting and two box-projected local reflections per Skybox | Legacy light arrays retain their 32-light limit. Reflection volumes use imported maps. Live refresh and baked indirect lighting remain open. |
| Camera effects | HDR intermediate, tone mapping, exposure compensation and histogram adaptation, bloom, grading, optional per-channel color levels or palette in either mode, vignette, depth edges, FXAA, MSAA and a custom full-screen material | Temporal reconstruction, motion blur, SSAO, SSR, depth of field, LUT grading and volumetrics remain open. The display is SDR. |
| Orthographic Polyx | Three-axis snapping for camera and object pivots, animated roots, attached spotlights, world canvases, particles, held poses, point presentation, pan crop, adjustable ink width and color, palettes, grid-aligned dithering, wall reveal, coverage-aware selection and independent portrait | Full reference artwork and long camera-path replay still need visual sign-off. Intact ink requires a separate compatible HDR layer with readable depth. |
| Scale | Repeated opaque meshes, static LOD with hysteresis, ordered transparency, instanced particle billboards, BC1 and BC3 textures with RGBA fallback, shader and driver caches | The 10,000-object case measures submission with repeated triangles. Outdoor occlusion, animated LOD, soft particles, intersecting transparency and budgeted mip streaming need independent tests and implementation. |
| Polyx texel splatting | On by default for both projections. Static probe, forward eye color and depth, geometry repair, custom surface and vertex/fragment shader checks | Experimental. Physics actors, animated characters and transparent surfaces render directly. Custom shaders refresh the probe every frame. |

The showcase is one editable studio with comparison cameras. The synthetic doorway, wall, lighting and crowd cases run inside the test executable. The full outdoor benchmark, long camera paths and comparison against the original reference artwork remain separate release checks.

## Interpreting GPU timing

Each profile warms up for 120 frames and measures 600 application updates. Frame percentiles cover consecutive updates. Average FPS includes the final queue drain. A separate 600-frame pass records timestamp queries and allocation and upload peaks. The GPU graphics interval and the transfer and compute interval are measured independently. GPU subpass measurements are parts of the graphics interval. Avoid adding them to the frame time.

These offscreen measurements exclude desktop presentation. They establish a reference for this small two-camera scene on one GPU. They do not predict frame rates for arbitrary games. The goal for each reference profile is a warmed p95 frame time below 16.67 ms at 1920 × 1080. The stress cases have separate costs.

## Measured results on the RTX 3060

Release x64, Windows, NVIDIA GeForce RTX 3060, Vulkan 1.4.351, driver identifier 2585198592. The renderer requests Vulkan 1.3. These figures are the median of three independent results for each statistic unless noted. They use the packed player, 1920 × 1080 offscreen, 17 visible meshes in the primary camera, and a live Standard portrait. Both main cameras use an orthographic size of 2.5. Polyx uses 270 logical rows and a 12 Hz pose rate.

| Profile | FPS | Frame p50 ms | p95 | p99 | GPU graphics p50 ms | p95 | p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Standard | 1040 | 0.846 | 1.859 | 2.090 | 0.805 | 0.807 | 0.809 |
| Polyx | 1936 | 0.460 | 0.930 | 1.556 | 0.291 | 0.293 | 0.294 |

| Profile | Shadow p95 ms | Transfer and compute p95 ms | Peak allocations MiB | Peak upload bytes per frame | FPS in each trial |
| --- | ---: | ---: | ---: | ---: | --- |
| Standard | 0.083 | 0.015 | 189.9 | 90512 | 1040, 1047, 1028 |
| Polyx | 0.078 | 0.017 | 199.2 | 98000 | 1954, 1936, 1895 |

Both profiles cleared the 16.67 ms reference target in every run. VMA totals include live allocations across heaps and retained targets from earlier cameras. The second profile follows the first in the same process. Treat these numbers as high-water marks for the process. Upload counts include streamed vertices, indices, uniform data, light bounds, joint palettes and texture uploads in the measured interval. The test only measures warmed frames. In one separate validation run, the PBR program took 692.80 ms cold and 11.95 ms warm in the isolated shader cache test.

### Character stress

The comparison binary was copied from the original Release output before rebuilding the renderer on branch base `5187fa4`. The same 1280 × 720 animation benchmark advances the characters, draws six meshes per actor with culling disabled and waits for GPU completion for each frame. It discards four frames and reports twenty. Each pose has a different start time. The old player did not contain the new two-camera benchmark.

| Actors | Original p50 ms | Original p95 ms | Updated p50 ms | Updated p95 ms |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 1.785 | 2.889 | 1.773 | 2.349 |
| 10 | 1.801 | 2.371 | 1.817 | 2.271 |
| 100 | 3.278 | 4.583 | 2.421 | 3.346 |
| 500 | 14.425 | 16.231 | 11.343 | 13.772 |
| 1000 | 28.972 | 31.283 | 22.260 | 23.313 |

At 1,000 actors the median of the three p95 results fell by 25.5%. Individual updated p95 measurements were 23.072, 28.608 and 23.313 ms. All three exceed a 60 FPS frame budget. In each trial the updated renderer recomputed all 6,000 mesh poses serially at the same instant, then verified the bounds, draw order and pixels against the parallel result. The separate one-character CPU and GPU skinning comparison at 0, 0.12 and 0.34 seconds found zero channel differences above the test tolerance of three byte values.

A separate GPU submission test draws 10,000 identical triangles in 157 calls with independent renderer colors. It does not measure a full outdoor scene.

### Polyx motion and texel splatting

The camera tests exercise all four combinations of Pixel Snapping and Texel Splatting in both projections. During Play, disabling Pixel Snapping keeps the orthographic camera at a fractional position with the probe active. Stop restores the saved camera settings.

The Play check moves a script-driven cube and a rigid body by 0.4 grid cells per tick. Both keep the same panel edges at 32 and 32.4 cells. At 32.8 cells each advances one cell, matching the simultaneous camera step. The animation scene checks a clip moving the root inside a skeleton. The skin, scripted rigid accessory and attached spotlight must stay together. The Vulkan particle check uses adjacent Polyx and Standard cameras in one submission.

The Vulkan material test checks the same Lit and PBR responses under both modes. It checks full color, opt-in reduction, palette precedence and clearing a palette. A custom surface shader, an explicit vertex/fragment shader with no separate depth pass and Flat all participate in splatting. A green mesh at the same depth exposes unexpected raster repair. The orthographic test places a static mesh between depth steps, selects Self snapping, checks a one-output-pixel pan and verifies the image stays still with Smooth Pan off. The test also checks camera-dependent tint, animation, cutouts, screen-space gradients, offset viewports and HDR exposure.

The perspective Vulkan doorway test compares the same 12 views against 101,742 covered reference pixels. It includes a foreground occluder. The reported GPU times below come from a single validation run on this small fixture. They are useful for comparing paths within the test. The test also performs synchronous readback outside those GPU intervals.

| Technique | Missing | Excess | False blockers | Leaks | Repair samples | GPU ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Direct reference | 0 | 0 | 0 | 0 | 0 | 0.059 |
| 48-row raster | 714 | 556 | 1,078 | 1,024 | 0 | 0.056 |
| Raw splats | 6,214 | 232 | 702 | 502 | 0 | 0.242 |
| Camera-shaded splats with raster repair | 0 | 0 | 0 | 0 | 26,386 | 0.278 |

Repair supplied 25.93% of the reference samples. The probe uses world geometry while the camera uses snapped object pivots. A patch needs valid depth at its projected center as well as each covered pixel. The test used three probe captures and a forward eye draw each frame. This cost more than direct rendering on the RTX 3060 at 96 × 96. Splatting remains experimental. Check longer paths, thin geometry, moving subjects, rapid camera changes, temporal stability and peak memory before shipping. Disable it per camera to compare the cost.
