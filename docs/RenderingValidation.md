# Rendering verification

Use **Project Manager → New Project → Include editable rendering showcase** to create an independent copy. Choose the project pipeline in the same dialog. The default is Rasterized. The sample contains a studio scene, a live portrait, a rig, material examples and editable files under `Assets/Rendering`. The water material is available for a subdivided XZ surface.

Choose **Polyx** at creation to start with an orthographic main camera, 180 rows and Smooth Pan. Check for at least 2x scale in the camera Inspector before comparing smooth and stepped movement. The [Game guide](../Resources/Docs/Editor/Game.md#polyx) explains how to adjust the grid.

For a 12 Hz world with a continuously animated portrait, choose Polyx, set 270 rows in Project Settings > Graphics, and use an orthographic main camera with a pose rate of 12. Leave the portrait at a pose rate of 0. Playback speed, physics and animation events use the simulation clock. The benchmark sets these options for the comparison without saving them back to the project.

See the [shader manual](../Resources/Docs/Assets/Shaders.md), [camera API](../Resources/Docs/API/Camera.md), [renderer internals](Vulkan.md) and [test setup](Testing.md). The [roadmap](RenderingAndShadingPlan.md) includes future work. This page distinguishes the tested implementation from those proposals.

## Pipeline isolation

Export the same showcase as loose files and as a packed game for each pipeline. Check the program list in `Game_Data/GameConfig.json` and the running player. Each game should contain one executable and only the startup and selected quality profiles for that pipeline.

| Check | Rasterized | Ray-tracing | Polyx |
| --- | --- | --- | --- |
| `Shaders/TexelSplat.lssbin` | Absent | Absent | Present |
| `LS_RayResults` in the PBR fragment program | Absent | Present | Absent |
| Camera `TexelSplatting` and mesh `PolyxStatic` | False, writes ignored | False, writes ignored | Both default to true |
| Orthographic and perspective views | No texel probe | No texel probe | Game can capture a probe. Scene stays Rasterized |

Use an opaque static mesh for the probe check. Test a custom surface shader as well as a built-in material. Reopen each project after changing its pipeline and confirm that the original camera and mesh preferences return when switching back to Polyx.

## Standard 3D

Use the [reference scenes](../tools/Standard3DBenchmark/README.md) to compare the
Standard path. Keep controlled comparisons separate from the local Vault showcase.
A new mesh, a different light or a changed camera path invalidates a before/after
frame comparison. Source asset packs stay in the local Vault.

- Check **Standard 3D quality** in [Project Settings](../Resources/Docs/Editor/Project-Settings.md#standard-3d-quality).
  At native resolution use render scale 1. Compare FXAA and MSAA separately.
- New Standard scenes use a metre per unit, a neutral sky at 1, diffuse sky scale 0.65,
  a directional light at 2.7, exposure 0 EV, tone mapping and FXAA. For a grey card set
  linear albedo to 0.18 (about 0.461 sRGB), metallic to 0 and roughness to 1.
  Disable automatic exposure and post effects when comparing linear readbacks.
- Compare [debug views](../Resources/Docs/API/Camera.md#standard-3d-quality) for depth,
  normals, light count, shadow atlas, occlusion and indirect light. Inspect sky fallback,
  [prepared atlas and probe grid](../Resources/Docs/Assets/BakedLighting.md) with direct
  lighting off. Re-enable direct lighting and inspect specular separately.
- Check transparent inputs with MSAA on and off. Remove the last depth and color
  consumers, set occlusion strength to zero and let every in-flight slot retire.
  Check the trace for unused copies and prepasses. Hardware timings below from earlier
  revisions remain historical measurements.

### Reference scenes with linked lighting

All nine Vault scenes passed reimport and export checks. Vulkan validation reported zero
errors in 180 player frames across the three projects. A separate offscreen Release run
used the saved quality settings, 4× MSAA and native 1920 × 1080 on the RTX 3060.
The driver warmed up for 120 frames, measured 600 updates and replayed the same
poses for GPU timestamps. Five full-resolution images per scene passed the camera
movement, uniform frame and missing-shader checks.

| View | Average FPS | Frame p95 ms | GPU p95 ms | Frames above 16.67 ms |
| --- | ---: | ---: | ---: | ---: |
| Courtyard | 106.1 | 11.49 | 10.54 | 0 |
| Floodwater and mist | 103.5 | 11.56 | 11.34 | 3 |
| Cel, PBR and custom wind | 118.0 | 10.44 | 9.73 | 0 |
| Metal finishes | 154.5 | 7.85 | 7.31 | 0 |
| Camera cut | 128.8 | 9.86 | 9.24 | 0 |
| 96 extra local lights | 81.1 | 14.48 | 13.39 | 11 |
| Apothecary with prepared lighting | 166.5 | 8.60 | 6.93 | 0 |
| Apothecary without prepared lighting | 160.7 | 8.43 | 7.15 | 1 |
| Fox crossing the gate | 274.4 | 4.73 | 4.41 | 0 |

All nine cases met 16.67 ms p95 on this run. The two apothecary measurements are
too close to establish a performance difference. These projects use panoramic skies.
The separate six-face skybox test covers filtering and reuse after lighting edits.

### Forward+ stress tests with scene lighting

The updated Vault projects use one [Lighting asset](../Resources/Docs/Editor/Lighting.md)
per scene. The following runs used an offscreen x64 Release player on an RTX 3060
with driver 616.92. Each case warmed up for 120 frames and then measured 600 frames
at 1920 × 1080 with 4× MSAA, eight-sample half-resolution SSAO, fog and bloom.
Presentation, validation and the editor were off. The CPU column excludes fence waits.
CPU and GPU times overlap. Frame time includes waits.

| Case | Average FPS | Frame p95 ms | CPU p95 ms | GPU p95 ms | Frames above 16.67 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Courtyard | 141.6 | 9.03 | 2.66 | 8.09 | 0 |
| Moving camera | 170.7 | 8.66 | 3.00 | 7.63 | 0 |
| 32 moving local lights | 100.4 | 13.62 | 4.54 | 12.59 | 1 |
| 512 added meshes | 111.2 | 12.01 | 11.96 | 8.84 | 1 |

All four cases met the p95 target in a single run each. Textures peaked at 213.4 MiB
and attachments at 364.2 MiB. These are tracked allocations. The dense scene spent
more time on CPU work. The shadow test filled 16 tiles with up to 24 requests left
without a shadow map. It recorded 107 changes in residency over 600 frames.

The separate quality sweep used **12 samples at full resolution** for the baseline.
Frame p95 was 11.45 ms, with 11.58 ms on repeat. Eight samples at half resolution
measured 8.97 ms and disabling SSAO measured 7.39 ms. At 75% render scale with the
baseline settings, p95 was 7.88 ms. See the [benchmark procedure](../tools/Standard3DBenchmark/README.md#stress-the-forward-player).
These single-run results do not establish parity with URP or a speedup over earlier
captures with different settings.

### Earlier Vault player results

The seven reference views met the 16.67 ms p95 target on the test machine.
**Stage 1 visual acceptance remains open.** The earlier controlled URP run used
different assets. There is no matched URP run of these Vault scenes.

These are uncapped, offscreen Windows x64 Release runs on an RTX 3060 with driver
616.92. Each run used 120 warm-up frames, 600 timed frames at native 1920 × 1080 with
4× MSAA and a separate replay for GPU timestamps. The table gives medians across
runs. The slow-frame count totals all runs. Peak memory covers allocations tracked
by the renderer. Presentation, editor UI and validation were disabled.

| Vault view | Runs | FPS | Frame p95 | GPU median | Peak MB | Frames above 16.67 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Courtyard with foliage | 3 | 81.7 | 14.30 ms | 12.00 ms | 590 | 4 / 1,800 |
| Apothecary with prepared lighting | 3 | 147.5 | 8.76 ms | 6.75 ms | 1,026 | 4 / 1,800 |
| Fox walking through the gate | 3 | 228.0 | 5.34 ms | 3.87 ms | 564 | 0 / 1,800 |
| Floodwater and mist | 2 | 82.8 | 14.10 ms | 12.03 ms | 645 | 4 / 1,200 |
| Polished and rough lanterns | 2 | 122.2 | 9.72 ms | 8.00 ms | 590 | 5 / 1,200 |
| Cel, PBR and custom wind | 2 | 99.0 | 12.08 ms | 9.82 ms | 567 | 2 / 1,200 |
| Pan with camera cut | 2 | 102.6 | 11.47 ms | 9.51 ms | 567 | 9 / 1,200 |

The separate stress view added 96 local lights. The final two runs reached 60.5 FPS,
18.89 ms p95, 16.19 ms median GPU time and 657 MB peak tracked allocations.
542 of 1,200 frames exceeded 16.67 ms. The shader skips shadow searches for lights
without shadows and skips the PBR highlight outside a light’s range or cone.
This did not produce a repeatable frame-time improvement in the stress view.

The packed player repeated all 25 captured poses byte for byte with a fixed 60 Hz
simulation step and uncapped frame timing. The apothecary’s first and last
runs differed by at most one 8-bit channel value at up to 23 pixels per frame.
The room uses a prepared atlas on two floor panels and 180 authored probes.
Open the indirect view to inspect how the blue window and orange shelf lighting
reach the floor. The fox uses 20 authored probes at the gate. These historical fixtures use prepared data.
The [editor baker](../Resources/Docs/Assets/BakedLighting.md) now supports automatic charts and indirect lighting.

Run Vulkan correctness tests separately. The Release suites covered transparent
camera coverage, a forced 2× MSAA fallback to 1×, opaque snapshots, local reflection
capture, UV chart validation, baked lighting, Polyx, the managed API and exports.
The Vulkan test measured a cold PBR compile at 1,244 ms and a warm cache load at
14 ms. Use the [render trace](Vulkan.md) to investigate CPU waits and uploads.

The [same-settings courtyard comparison](../tools/Standard3DBenchmark/README.md)
measured 9.54 ms p95 on the original renderer and 9.67 ms on the updated build.
Enabling 12-sample ambient occlusion and height fog increased p95 to 14.30 ms.
The comparison and individual quality measurements preceded the final light-loop
optimization. Keep reports with the executable hashes when comparing revisions.

### Earlier quality costs

Each row changes one option or preset from the enhanced courtyard. These single
runs show approximate costs. Native p95 moved from 14.11 to 14.85 ms over the
sweep. Differences within that drift need more samples.

| Setting | Raster | Frame p95 | GPU median | Peak MB |
| --- | --- | ---: | ---: | ---: |
| Native, 4× MSAA, 12 AO samples | 1920 × 1080 | 14.11 ms | 11.96 ms | 590 |
| AA off | 1920 × 1080 | 12.36 ms | 10.81 ms | 516 |
| FXAA only | 1920 × 1080 | 13.72 ms | 10.67 ms | 516 |
| 2× MSAA | 1920 × 1080 | 15.20 ms | 11.68 ms | 622 |
| 75% render scale | 1440 × 810 | 10.71 ms | 8.92 ms | 610 |
| Shadow limit 512, distance 26 m | 1920 × 1080 | 13.91 ms | 12.41 ms | 581 |
| 4 AO samples | 1920 × 1080 | 12.55 ms | 10.46 ms | 590 |
| 8 AO samples | 1920 × 1080 | 13.57 ms | 11.61 ms | 590 |
| AO off | 1920 × 1080 | 10.14 ms | 8.27 ms | 572 |
| Height fog off | 1920 × 1080 | 14.52 ms | 12.49 ms | 590 |
| Native repeat | 1920 × 1080 | 14.85 ms | 12.50 ms | 590 |

The player reported each requested raster and AA mode. Disabling AO removed its
depth pass. None of these courtyard runs recorded an opaque snapshot copy.
Scaled runs retain full-resolution output. Cached targets can affect the peak.

## How to reproduce

Build the [local test runner](Testing.md) in Release x64. Launch `LightsteamTests.exe` from an empty working directory with the option below. Each showcase run creates a fresh project. For the editor integration tests that import icons or meshes, use a disposable working directory containing copies of those files from the build's Resources folder.

| Option | Evidence |
| --- | --- |
| `--vulkan-test` | Read back GPU images and check coverage, lighting, camera composition, sampling, cache recovery, device limits and failed allocations. |
| `--vulkan-window-test` | Repeat with window resizing, minimize and restore. |
| `--polyx-pan-test` | Compare the Game panel's pixels during Play using a new Polyx project's default camera. Check smooth pan, stepped pan and fractional C# and Jolt motion against visible mesh edges. |
| `--rendering-showcase-export-test` | Import and reimport assets and run both loose and packed players. |
| `--api-test` | Exercise managed settings, renderer properties, camera feeds, picking, runtime overrides and game export. |
| `--rendering-showcase-benchmark` | Run an uncapped packed player with a fixed orthographic view and a live portrait in the same pipeline. |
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
| Camera composition | Versioned post-processing assets, project profiles, viewport and crop mapping, ordered feed updates, compatible shared layers, up to eight shared full-screen effects and a camera material, UI after world composition | The custom effects run before grading. Other insertion points and a general pass graph debugger remain open. |
| Materials | PBR imports, UV sets, tangent frame, vertex colors, skinning, generated materials, renderer overrides, HLSL surface helpers, automatic companion passes, reload and export | A motion pass alone does not provide motion history. Handwritten shaders need matching custom coverage where a solid fallback would be wrong. Clear coat, anisotropy, subsurface scattering and parallax materials remain open. |
| Lighting | Forward+ local light lists for surfaces, overflow and device fallback, direct lighting, directional cascades, point and spot shadows, panorama lighting and scene-linked lighting, receiver-local reflections and native CPU baking | Legacy light arrays retain their 32-light limit. The renderer uses at most two local probes per receiver. Captures are static. The baker evaluates standard material inputs, sky visibility, emission and one diffuse bounce. |
| Camera effects | HDR intermediate, tone mapping, exposure compensation and histogram adaptation, bloom, grading, optional per-channel color levels or palette in either mode, vignette, depth edges, FXAA, MSAA and a custom full-screen material | Standard adds SSAO, white balance and height fog. Temporal reconstruction, motion blur, SSR, depth of field, LUT grading and volumetrics remain open. The display is SDR. |
| Orthographic Polyx | Three-axis snapping for camera and object pivots, animated roots, attached spotlights, world canvases, particles, held poses, point presentation, pan crop, adjustable ink width and color, palettes, grid-aligned dithering, wall reveal, coverage-aware selection and independent portrait | Full reference artwork and long camera-path replay still need visual sign-off. Intact ink requires a separate compatible HDR layer with readable depth. |
| Scale | Repeated opaque meshes, static LOD with hysteresis, ordered transparency, instanced particle billboards, BC1 and BC3 textures with RGBA fallback, shader and driver caches | The 10,000-object case measures submission with repeated triangles. Standard billboards support soft intersections. Outdoor occlusion culling, animated LOD, intersecting transparency and budgeted mip streaming remain open. |
| Polyx texel splatting | On by default for both projections. Static probe, forward eye color and depth, geometry repair, custom surface and vertex/fragment shader checks | Experimental. Physics actors, animated characters and transparent surfaces render directly. Custom shaders refresh the probe every frame. |

The showcase is one editable studio with comparison cameras. The [Vault benchmark](../tools/Standard3DBenchmark/README.md) exercises textured outdoor and indoor scenes, camera motion, distinct geometry and shadow turnover separately. Artist reference comparisons remain a release check.

## Interpreting GPU timing

Each profile warms up for 120 frames and measures 600 application updates. Frame percentiles cover consecutive updates. Average FPS includes the final queue drain. A separate 600-frame pass records timestamp queries and allocation and upload peaks. The GPU graphics interval and the transfer and compute interval are measured independently. GPU subpass measurements are parts of the graphics interval. Avoid adding them to the frame time.

These offscreen measurements exclude desktop presentation. They establish a reference for this small two-camera scene on one GPU. They do not predict frame rates for arbitrary games. The goal for each reference profile is a warmed p95 frame time below 16.67 ms at 1920 × 1080. The stress cases have separate costs.

## Measured results on the RTX 3060

Release x64, Windows, NVIDIA GeForce RTX 3060, Vulkan 1.4.351, driver identifier 2585198592. The renderer requests Vulkan 1.3. These figures are the median of three independent results for each statistic unless noted. They use the packed player, 1920 × 1080 offscreen, 17 visible meshes in the primary camera, and a live portrait in the same pipeline. Both main cameras use an orthographic size of 2.5. Polyx uses 270 logical rows and a 12 Hz pose rate.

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
