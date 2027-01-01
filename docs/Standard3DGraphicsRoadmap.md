# Standard 3D graphics roadmap

**First milestone — URP-quality Standard 3D.** Aim for the image quality, scalability and
ease of customization of Unity's Universal Render Pipeline (URP). A new scene should look
convincing in daylight. A furnished room should show bounced light. Foliage and fine detail
should stay stable in motion. Artists should be able to mix physically based rendering
(PBR), Cel and custom HLSL in one view.

**After that milestone**, add selected features inspired by Unity's High Definition Render
Pipeline (HDRP). Each enhancement is optional and off by default. A game can use better
reflections without enabling volumetric fog, for example.

Keep **one Vulkan Forward+ renderer**. URP and HDRP describe visual targets and development
priorities. The camera modes remain Standard 3D and Polyx. Preserve existing scenes, materials,
custom shaders and the separation between art style and camera sampling. The
[shared rendering plan](RenderingAndShadingPlan.md) covers the common architecture and Polyx.
The phase numbers below apply to Standard 3D only. Shader Graph remains outside scope.

## Baseline before phases 0–6

| Area | Available today | What the player still sees |
| --- | --- | --- |
| New scenes | [Default camera](../Source/Camera.h), one [directional light](../Source/SceneFormat.cpp) and ambient color | No environment map, shadows, tone mapping or anti-aliasing by default. The [showcase](../Source/ProjectCreation.cpp) explicitly configures more lighting. |
| Materials | [GGX metallic/roughness PBR](../Resources/Packages/Rendering/ShaderLibrary/Lighting.hlsl), normal, occlusion and emission maps, Lit, Cel and custom surfaces | Rough metals and small highlights need better filtering. New materials start on Lit. |
| Indirect light | Ambient color or sky irradiance, prefiltered panorama and two imported box-projected reflection maps per skybox | A lit wall cannot bounce its color onto a character. A moving object is missing from static reflections. |
| Shadows | Three sun cascades, point and spot maps, depth bias and filtering | The original 16-tile atlas could run out of space. A point light needs six tiles. |
| Image stability | FXAA or MSAA, generated motion shader pass | No complete previous-frame camera, object and bone history for temporal reconstruction. |
| Post-processing | HDR intermediate, exposure and histogram adaptation, tone mapping, bloom, basic grading and custom effects | Limited local grading, depth and atmospheric effects. Output is SDR. |
| Scale | Frustum culling, instancing, static mesh levels of detail and mipmaps | Grazing angles need better filtering. Measure visibility costs and texture pressure in dense environments. |

See [rendering internals](Vulkan.md) and [existing validation results](RenderingValidation.md).
The table records the starting point. See [Standard 3D verification](RenderingValidation.md#standard-3d) for implementation status and measured limitations.

## Stage 1 — URP-quality Standard 3D

Use phases 0–6 to decide where to spend the frame budget. Compare each change with the
same references. A lightweight Cel scene should be able to skip ambient occlusion, baked
lighting and temporal effects while using the same renderer as a furnished PBR interior.

### 0. Establish the visual benchmark before development

Build matching scenes in Lightsteam and Unity 6 URP using desktop Forward+. Reuse the
editable [rendering showcase](../Source/ProjectCreation.cpp) where possible. Record both
engines' starting images and frame times at native 1920 × 1080 using the
[measurement procedure](#performance-and-acceptance). Save the Unity and URP versions,
renderer settings, assets and camera paths so later comparisons can reproduce the baseline.

Match world scale, geometry, textures, animation timing, camera framing, sun direction,
environment, exposure and display transform. Use a grey card and a metallic/roughness chart
to match brightness across engines. Lock exposure except when testing adaptation. Document
any differences in shaders or lighting that cannot be matched.

| Reference | What to compare in stills and motion |
| --- | --- |
| Daylight and foliage | Leaf coverage, grazing angles, distant shimmer and cascade transitions during a pan |
| Furnished interior | Sky occlusion, contact shadows, bounced wall color and leaks at corners |
| Animated character | Skinning, ground contact and lighting across a doorway |
| Reflective objects | Rough and polished metals, dielectric highlights and transitions between local probes |
| Water, glass and particles | Refraction, fog, sorting and soft intersections against opaque geometry |
| Stylized environment | Cel, PBR and custom HLSL in one view, with equivalent authored shading in URP |
| Moving camera and actors | Thin rails, displaced surfaces, disocclusion, camera cuts and overlays |

Run a dense many-light scene separately to expose performance limits. Record visible
differences by scene and frame. A missing reference leaves that comparison pending.

### 1. Get materials and imports right

- Use PBR by default for new Standard 3D materials. Preserve authored import settings,
  existing projects, Lit, Cel and custom shaders. Retain manual edits on reimport.
- Preserve per-axis repeat, clamp and mirror modes. The [glTF importer](../Source/GltfImport.cpp)
  must retain non-repeat addressing. Check UV transforms, color space,
  normal maps, mip generation and cutout coverage. Support anisotropic filtering where available.
- Add masked detail color and normal maps with independent tiling. Keep unused layers free
  of texture reads. Improve rough reflections with a preintegrated BRDF lookup and filter
  specular highlights to reduce shimmer.
- Fix masked Unlit imports, light ramp endpoints and culling bounds for displaced surfaces.
  Use the shared lighting helpers in the explicit shader template. Keep automatic surface
  passes consistent for deformation, clipping, shadows, depth, picking and motion.

**Check** a clamped atlas, mirrored texture, UV1 material, angled floor, foliage cards,
displaced water and the material chart. Compare imports and reimports in new and saved
projects. Check that the exported player displays the same materials.

### 2. Calibrate lighting, shadows and reflections

Link each Standard 3D scene to a [Lighting asset](../Resources/Docs/Editor/Lighting.md).
Use the same environment in Scene, Game and the player. Give new Standard 3D scenes
a neutral high dynamic range (HDR) environment, a shadowed sun,
calibrated exposure, tone mapping and supported anti-aliasing. Preserve existing scene values.
Document the world scale, reference light intensity and exposure used for the grey card.
Keep lighting and blending linear and apply exposure and display conversion once each.

Prioritize lights affecting visible receivers when allocating shadow tiles. Preserve relevant
offscreen casters. Tune cascade coverage, filtering and bias. Capture and filter local
reflection probes in the editor, blend overlapping volumes and fall back to the sky. Verify
reflections independently of diffuse baking.

**Check** a fresh scene against the daylight reference. Inspect feet, thin leaves, moving
lights under atlas pressure and a polished object crossing probe boundaries. Watch for
detached shadows, acne, popping and sudden brightness changes.

### 3. Add surface detail and transparent effects

- Apply scalable screen-space ambient occlusion (SSAO) to indirect lighting. Start with
  normals reconstructed from depth. Use a normal buffer when the quality or measured cost
  warrants it. Check for halos and double darkening from material occlusion.
- Support simple decals on opaque receivers for markings, dirt and damage. Start with the
  simplest technique that handles the reference scene. Check lighting, clipping and overlap.
- Let transparent shaders request readable scene depth and a completed color snapshot of
  the opaque scene and sky before transparency. Expose both through the
  [shared HLSL helpers](../Resources/Docs/Assets/Shaders.md). Skip unused copies. Use depth
  for soft particles and shoreline fades, and color for simple refraction and distortion.
  Define the fallback when an input is unavailable.

**Check** smoke touching a wall, glass over water, a decal across a corner and a cutout in
front of fog. Verify depth at multisampled edges, transparent sorting and lighting. Inspect
a frame with every consumer disabled for unnecessary copies, targets or prepasses.

### 4. Finish post-processing and stabilize the image

Tune filmic tone mapping and HDR bloom. Add white balance, basic grading and height fog.
Fix transparent camera grading and unnecessary camera stack fallbacks. Apply fog consistently
to opaque and transparent surfaces. Keep screen UI sharp at output resolution.

Validate fast approximate anti-aliasing (FXAA) and multisample anti-aliasing (MSAA) first.
Address shimmer from mipmaps, alpha coverage and specular highlights at the source. Save
motion sequences showing any remaining instability for phase 6.

**Check** a doorway exposure change, foliage, thin rails, highlights, particles, a live
portrait and an empty overlay. Compare Game view and exported output for clipped highlights,
double grading, incorrect alpha, blurred UI and flicker.

### 5. Add baked indirect lighting

1. **Start with prepared lightmaps and light probes.** Sample lightmaps on static surfaces
   and interpolate probes for moving actors. Validate non-overlapping lightmap UVs
   and chart padding. Both [mesh UV sets](../Source/MeshRenderer.h) can already drive
   [material textures](../Resources/Packages/Rendering/ShaderLibrary/Surface.hlsl). Preserve authored UVs, use separate
   bake coordinates where needed and store the atlas, scale and offset per renderer.
2. **Keep direct light and shadows live.** Bake indirect bounce, emissive contributions
   and sky light weighted by visibility. Store linear diffuse irradiance divided by π,
   before applying the receiving material's albedo. Apply that factor once across baking
   and import. Valid lightmaps or probes replace ambient or sky diffuse in
   [shared lighting](../Resources/Packages/Rendering/ShaderLibrary/Lighting.hlsl). Keep specular reflections separate.
   Fall back to ambient or sky diffuse where bake data is absent.
3. **Build the editor workflow progressively.** Preview the result, flag invalid UVs, stale
   bakes and missing probe coverage, and package the data with the scene. After the runtime
   passes the room test, add automatic UV generation, atlas packing and native baking as
   authoring needs justify them. Prepared data is sufficient for the first quality milestone.

**Check** two instances of one UV1-textured mesh under different lighting. Move a character
past a colored wall and through a doorway. Inspect bounce, seams, leaks and probe transitions.
Compare direct-only, indirect-only and combined output. Under a uniform, unobstructed sky,
check that a grey card matches across lightmaps, probes and sky fallback with exposure
locked and other lights disabled. Verify both loose and packed exports.

### 6. Scale quality and validate performance

Expose project quality settings for shadow resolution and distance, render scale,
anti-aliasing and effect quality. Allow camera overrides where useful. Show the effective
settings when a device falls back. Changing quality must preserve camera mode, materials
and art direction. Measure scaled output separately from native-resolution comparisons.

From phase 0, track CPU and GPU time, GPU memory and upload stalls. Add debug views
for depth, normals, light clusters, shadow tiles, occlusion and baked lighting as each
feature arrives. Use GPU time and memory per pass to choose the next optimization.

| Evidence | First action | Escalate only if the problem persists |
| --- | --- | --- |
| Texture pressure or loading stalls | Optimize mip chains, use BC5/BC7 compression where supported and schedule asynchronous uploads | Budgeted mip streaming |
| Dense scenes miss the frame budget | Inspect culling, batches, overdraw and mesh or animation levels of detail (LOD) | GPU visibility, indirect draws or hierarchical depth occlusion for a measured bottleneck |
| Visible shimmer survives phase 4 | Compare filtered materials and FXAA or MSAA along the same path | Offer temporal anti-aliasing (TAA) if it improves stability within budget |

If TAA is warranted, provide motion vectors with previous camera, object, instance and bone
transforms, stable instance identities and prior deformation time. Add jitter, reprojection,
neighborhood clamping and rejection of newly visible pixels. Keep history per view and reset
it on cuts or incompatible resizes. Verify zero motion for stationary geometry after removing
jitter. Check moving limbs, ghosting, transparencies and camera previews. Other views should
incur no temporal passes or history allocations.

### Stage 1 acceptance

- Each phase 0 reference scene must pass its listed visual checks at native resolution
  with Stage 2 disabled. Resolve visible defects, including those present in the starting
  build. Document why any remaining differences from URP are acceptable. Leave the
  milestone open if a required comparison is pending.
- Meet **16.67 ms p95** in each warmed 1080p Release reference scene on the RTX 3060.
  Report many-light stress results separately. Follow the
  [performance procedure](#performance-and-acceptance) throughout development.
- Check new and existing scenes in the editor, loose player and packed player. Verify that
  custom shaders retain their lighting, cutouts, deformation and selection behavior.
- Verify in a frame capture that disabling the last consumer removes dedicated passes,
  targets, copies and history. Check a lightweight Cel scene and a multi-camera scene.
  Record fallback behavior and the cost of each quality setting.

## Stage 2 — Optional HDRP-quality features from phase 7 onward

The optional features below use the same Forward+ view, light clusters and scene assets.
Start with the existing camera. Change one control at a time and compare the same view.
The defaults leave advanced effects disabled. Ordinary PBR also compensates for energy
lost on rough surfaces. Existing materials keep their assigned shaders.

| Where to start | Available controls | Cost and fallback |
| --- | --- | --- |
| [Project or camera quality](../Resources/Docs/API/Camera.md#standard-3d-quality) | GTAO, contact distance, PCSS radius, static shadow caching and screen reflections | GTAO and sun contacts share demand-driven depth. Dynamic or uncertain caster coverage forces a tile redraw. SSR builds four min/max levels at 4×, 16×, 64× and 256× reductions over the full-resolution depth copy. Only reflection receivers replay with equal depth, before decal application. A miss retains local or sky lighting. |
| [Reflection probe component](../Resources/Docs/API/Skybox.md#live-reflection-probes) | Baked, realtime and planar modes, resolution, refresh interval and plane tolerance | One shared cube face per frame plus at most one visible mirror per Standard view. No recursive captures or readback. |
| [Scene Lighting](../Resources/Docs/API/RenderSettings.md#standard-3d-scene-lighting) | Sun-linked atmosphere, animated cloud layer, volumetric fog, shafts and dynamic diffuse GI | A custom panorama takes precedence over procedural atmosphere. The CPU traces a bounded number of probes each frame. Retain the bake for uncovered regions. |
| [Lights](../Resources/Docs/API/Light.md#physical-units-and-color-temperature) | Lux, lumens, kelvin and rectangular emitters | Area lights use solid-angle diffuse illumination, a rectangular specular approximation and either center-sampled raster shadows or ray samples on the emitter. |
| [Materials and HLSL](../Resources/Docs/Assets/Shaders.md#layered-surface-example) | Layered PBR and Glass, parallax, height normals, coat, anisotropy, sheen, subsurface diffusion, transmission, absorption and refraction | A depth-aware screen-space diffusion profile supplements local scattering. Glass samples completed layers behind the current draw. Author a surface once for depth, picking, shadows, motion and captures. |
| [Post-processing](../Resources/Docs/API/PostProcessing.md) and [camera](../Resources/Docs/API/Camera.md#standard-3d-quality) | Dynamic resolution, temporal reconstruction, RGB grading, LUT, local exposure, focus blur, motion blur, grain, distortion and chromatic aberration | Temporal effects use current and previous geometry, invalidate history at cuts and precede the output UI. Unsupported or shared-depth views use the compatible spatial path. |

### Stage 2A–2G implementation

Standard 3D keeps one Forward+ material pass. Optional Vulkan ray queries supply
shadow visibility and incoming light. A surface can evaluate the same values with
a PBR response, cel bands or custom HLSL. Choose each effect in the scene's
[Lighting window](../Resources/Docs/Editor/Lighting.md#hardware-ray-tracing).

| Phase | Implementation | Remaining limits to check in a game |
| --- | --- | --- |
| 2A | EV100, pre-exposure, exposure-aware history, sky reprojection and reactive transparency. Physical camera aperture and shutter now affect the enabled lens effects. | Transparent motion represents the nearest layer. Perspective defocus assumes a 24 mm vertical sensor and metre-based scenes. The swapchain remains SDR. |
| 2B | Area highlights, 28 shadow tiles, hierarchical screen reflections, hardware shadows and glossy ray reflections. The visibility pass supplies shaded normals and roughness for reflection rays. | Four primary ray shadow channels per view. Base and coat share a reflection sample. A depth program without capture support triggers geometric normal reconstruction for the view. |
| 2C | Directional probes, two detail grids, adaptive placement and single-bounce GI. Ray hits evaluate up to 32 lights at the hit position. A 5 × 5 filter uses surface normals and plane distance to smooth diffuse bounce after temporal accumulation. | Bounded CPU probe refresh. Additional shadowed lights need a matching caster mask. Large worlds still need more coverage. |
| 2D | glTF transmission and alpha coverage are independent. Unsupported required material extensions fail import. Forward+ and reflected metal share an isotropic GGX term. | Glass remains screen-space. Skin diffusion still filters scene color. Ray hits cannot evaluate arbitrary material programs or shader-only displacement. |
| 2E | Hemispherical sky irradiance, depth-clipped clouds and shared cloud transmission for direct, ray and probe lighting. | Sky irradiance uses mean cloud cover. Overlapping air, fog and cloud volumes use approximate ordering. |
| 2F | Reuse unchanged per-flight scene acceleration structures. Skip rough reflections and reject invalid history using motion when available, hit distance and changes to lights and materials. | Profile dense vegetation and animated geometry. Half-resolution reconstruction still trades detail for speed. |
| 2G | The local hybrid benchmark checks successful per-effect activation across measured frames, timing replays and captures. Strict acceptance requires matched HDRP input, image tolerances and a frame budget. | Matched HDRP evidence and independent non-RT hardware testing remain outstanding. |

[RayLighting.cpp](../Source/Pipelines/RayTracing/RayLighting.cpp) chooses the geometry and lights.
[GraphicsRays.inl](../Source/Pipelines/RayTracing/GraphicsRays.inl) records acceleration builds,
barriers and the [compute pass](../Resources/Packages/Rendering/RayTracing/RayLighting.hlsl). Each camera owns
its two flight slots. Unsupported devices use raster lighting. See the
[Khronos build synchronization requirements](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBuildAccelerationStructuresKHR.html)
and the [Vulkan ray query example](https://docs.vulkan.org/tutorial/latest/courses/18_Ray_tracing/03_Ray_query_shadows.html).

Re-export players when the view constant layout changes. The current view uses
16,336 bytes including the sky coefficients. Compile `RayLighting.hlsl` for
`Trace`, `Trace` with `-DLS_TEXTURED_HITS=1` and `FilterDiffuse`.
When GI is active, each ray sample uses eight extra bytes for unfiltered
history. Forward+ still reads the original 32-byte lighting record.
The textured variant uses up to 64 imported image views.
Other maps use the CPU lighting samples. The reflection direction follows
[Heitz's visible GGX sampling method](https://jcgt.org/published/0007/04/01/paper.pdf).

For an HDRP comparison, match the physical camera and exposure first, then
the sun diameter, light sizes, shadow distance, geometry, masks and sample
counts. Include a moving occluder, an offscreen emitter and a transmissive
surface. Record coverage differences explicitly. See
[HDRP exposure](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/Override-Exposure.html)
and [HDRP ray-traced shadows](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/Ray-Traced-Shadows.html).

The following checks define ongoing acceptance for changes to each group.

### Upgrade shadow detail and reflections

- Offer ground-truth ambient occlusion (GTAO) as an alternative to SSAO, plus contact shadows
  and contact-hardening soft shadows (PCSS). Evaluate variable tile sizes and caching of
  unchanged shadow casters under atlas pressure.
- Add budgeted runtime probe updates, planar reflections for selected mirrors or water and
  screen-space reflections (SSR). Request roughness and hierarchical depth for SSR as needed.
  Fall back to baked probes and the sky when a hit leaves the screen.

**Check** shadow transitions, thin geometry, offscreen reflections and capture cost across
multiple cameras. Compare each option with the Stage 1 result.

### Light outdoor spaces and interiors

Extend phase 2 calibration with physical light units, color temperature and area lights.
Connect the sun, procedural sky, atmospheric scattering, environment lighting and exposure. Offer
volumetric fog, light shafts and clouds independently. Retain the simple sky and height fog.

**Check** dawn, noon, backlit haze and transitions from daylight to a room. Time the sky and
fog separately. Verify that sky lighting updates follow changes to the visible sky.

### Expand surface shading

Improve energy compensation for rough surfaces. Add height and parallax mapping, clear coat,
anisotropy, fabric sheen, subsurface scattering, transmission and thickness-based refraction
as projects need them. Expose shared functions through
[Lightsteam.hlsl](../Resources/Docs/Assets/Shaders.md). Keep ordinary PBR inexpensive and
limit shader variants to combinations with a measured benefit.

**Check** paint, brushed metal, skin, cloth, glass and wet stone under the same lighting.
Verify custom surface shaders in depth, shadow, motion and selection passes.

### Add advanced camera options

Evaluate dynamic resolution independently. Temporal upscaling needs reliable motion and
history. Reuse the phase 6 work if available or validate those inputs first. Add
lift/gamma/gain, color grading lookup tables, local exposure and blended volumes. Offer
depth of field, motion blur, grain, lens distortion and chromatic aberration individually.

**Check** against native resolution. Inspect exposure changes at windows, moving foreground
silhouettes and overlapping volumes. Preserve transparent coverage and keep UI, captions
and camera overlays sharp.

### Evaluate dynamic lighting

Compare dynamic probes and the single-bounce ray solution against the phase 5 bake.
Test moving lights, emissive objects and changing geometry. Measure the combined cost
of ray-traced reflections, shadows and diffuse GI. Repeat with device support disabled.

**Check** image quality, update latency, leaks, GPU memory and sustained frame times on
the same camera path. Keep every stage on the same Forward+ renderer. Deferred rendering
is permanently out of scope.

## Target frame order

The [Rasterized](../Source/Pipelines/Rasterized/RasterizedPipeline.cpp) and [Ray-tracing](../Source/Pipelines/RayTracing/RayTracingPipeline.cpp) pipelines use the same [Forward+ pass](../Source/ForwardPass.cpp) for each view.
[Camera composition](../Source/CameraRendering.cpp) owns the camera order and final output.
The [Vulkan backend](../Source/Graphics.cpp) owns targets, synchronization and retirement.

| Order | Stage 1 work when requested | Optional additions in Stage 2 |
| --- | --- | --- |
| 1 | Cull, choose levels of detail and schedule shadow updates | Refresh selected reflection probes and cached shadows |
| 2 | Supply depth on demand. Reconstruct normals or render them when needed. Produce motion only for temporal consumers. | Share depth with ray queries. Capture normals and roughness when tracing reflections. |
| 3 | Build light clusters and evaluate SSAO when enabled | Substitute GTAO, evaluate contact shadows and update dynamic GI |
| 4 | Draw the sky before geometry and shade opaque surfaces and decals with Forward+, indirect light and reflections | Include advanced materials, area lights and atmospheric sky |
| 5 | Apply height fog. Provide completed opaque color and depth on request, then draw sorted, fogged transparencies. | Build hierarchical depth and replay screen reflections before decals and integrate volumetrics before the transparent color snapshot |
| 6 | Resolve MSAA or optional TAA before the HDR finish. Apply bloom and tone mapping, then FXAA if selected. Composite UI at output resolution. | Use temporal upscaling and selected lens or grading effects before UI |

This is a dependency order. Combine or skip work when a view can reuse a result. Keep
transparent lighting conservative where opaque depth does not describe the visible surface.
Never sample a color attachment while writing the same image in a transparent draw.

## Performance and acceptance

Target the RTX 3060 at 1920 × 1080. Aim for a warmed **95th-percentile frame time of
16.67 ms or less**. Maximize sustained FPS at the chosen visual quality and pursue
**8.33 ms** where feasible. These are targets. Keep game VSync and frame limits separate
from uncapped benchmark settings.

- Replay the phase 0 scenes at fixed settings. Save stills and motion sequences before
  and after each change. Compare against both the previous Lightsteam build and the URP
  reference. Identify which differences improved, persisted or regressed.
- Repeat timed paths to measure run-to-run variation. Record the build,
  GPU driver, settings, internal and output resolutions, CPU and GPU timings, frame-time
  p50/p95/p99, stutters and peak memory. Measure cold shader compilation separately.
- Benchmark a warmed Release player with validation off. Run [correctness checks](Testing.md)
  separately with Vulkan validation on. Check editor, loose and packed builds.
- Report each scene separately at native resolution. Label runs with reduced render scale,
  a different quality setting or a device fallback so they cannot mask a regression.
- For each Stage 2 feature, compare the same scene with the feature off, on and off again.
  Use an HDRP capture for the specific visual effect where available. Record the incremental
  GPU time, frame-time change and memory cost. Verify that disabling it restores the baseline
  image and performance within measured run-to-run variation. Test the fallback on a device
  without the required capability. Measure common combinations separately.

## Forward+ ray lighting follow-up

These are offscreen Release measurements from an RTX 3060 with driver 616.92.
Each case used 124 warmup frames, 300 timed frames, a separate 300-frame GPU
replay and a 60-frame capture pass. The player reported shadows, reflections
and diffuse GI active on all 660 checked frames in each combined case. Ray
sampling used one sample at half the internal width and height. Output was
1920 × 1080 with validation and VSync off.

| Scene and internal resolution | Average FPS | P50 ms | P95 ms | P99 ms | Median ray GPU ms | Peak MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Medieval Village, native FXAA | 92.4 | 10.80 | 12.84 | 13.59 | 1.73 | 1053.9 |
| Meadow, native FXAA | 46.2 | 21.89 | 24.77 | 25.77 | 2.65 | 820.8 |
| Meadow, temporal 1152 × 648 | 84.7 | 11.58 | 14.56 | 16.08 | 1.27 | 720.3 |

Native Meadow still exceeds the 16.67 ms p95 target. Removing the ray workload
alone is unlikely to recover the full gap. Profile vegetation overdraw, opaque
shading and visibility at native resolution. Compare foliage in motion before
choosing a lower render scale. The project defaults remain unchanged.

On the Village façades, isolated red spikes fell from 603 to 215 per frame
with the diffuse filter. The measured median ray pass went from 1.46 to
1.73 ms. This local noise check counts pixels within x = 300–1179 and
y = 250–769 where the hybrid change in red minus green relative to raster
exceeds the mean change of the four adjacent pixels by more than 15 codes.
Exclude the one-pixel border and average all seven poses. This measures a
specific artifact. It does not establish a match to HDRP.

The Village repeat measured 93.7 FPS and 12.77 ms p95. Both Meadow runs
passed the live restoration check. Village did not. One Village run differed
by up to seven codes after restoration. In the repeat, the initial raster frame
59 differed from the identical pose at frame 1 before any rays were enabled.
The restored frame matched frame 1. This produced a 115-code peak difference
against the initial frame 59. Keep the original error threshold and investigate
the raster path before accepting the scene.

Forced fallback on the RTX 3060 activated zero ray effects. All 42 captures
matched a separate all-raster control byte for byte at the corresponding
frame numbers, including a small discrepancy between repeated poses in the
first case. Six fresh player runs passed the one-code rounding check. Neither
test covers hardware without ray query support. Matched HDRP images and frame
times are still required for visual and performance acceptance.

## Original Stage 2A–2G measurements

The [hybrid benchmark](../tools/Standard3DBenchmark/README.md#forward-ray-lighting)
used an RTX 3060, driver 616.92 and a Release offscreen player with validation
disabled. Each case warmed for 124 frames, measured 300 updates, replayed for
GPU timings and captured seven camera poses. VSync and frame limiting were off.
These are single runs of each configuration. Use the restored case to gauge
within-run variation.

Both Vault scenes used 1920 × 1080 native rasterization with FXAA. The additional
Meadow run reconstructed 1920 × 1080 from 1152 × 648, using motion vectors and
temporal history. Rays used half the internal width and height and one sample.
The ray column reports the GPU scope for tracing and acceleration builds.
The frame also includes shading, visibility and other camera work.

| Scene | Ray effects | FPS | P50 ms | P95 ms | P99 ms | GPU ms | Ray ms | Peak MiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Medieval Village | Raster | 129.4 | 7.46 | 9.50 | 9.94 | 7.16 | 0.00 | 978.5 |
| Medieval Village | Shadows | 115.5 | 8.36 | 10.92 | 12.08 | 7.78 | 0.34 | 1011.9 |
| Medieval Village | Reflections | 112.4 | 8.83 | 10.91 | 13.49 | 8.23 | 0.60 | 1011.9 |
| Medieval Village | Diffuse GI | 101.2 | 10.01 | 11.49 | 12.08 | 8.54 | 0.92 | 1011.9 |
| Medieval Village | All three | 93.8 | 10.46 | 12.93 | 21.93 | 9.83 | 1.42 | 1011.9 |
| Medieval Village | Restored | 126.3 | 7.76 | 9.93 | 10.48 | 6.89 | 0.00 | 979.3 |
| Meadow | Raster | 59.8 | 16.64 | 19.94 | 21.73 | 16.26 | 0.00 | 738.5 |
| Meadow | Shadows | 52.9 | 18.93 | 21.47 | 22.64 | 18.54 | 0.70 | 780.6 |
| Meadow | Reflections | 52.6 | 19.02 | 24.85 | 29.79 | 18.71 | 2.22 | 780.6 |
| Meadow | Diffuse GI | 47.4 | 21.06 | 25.13 | 32.15 | 20.72 | 2.44 | 780.6 |
| Meadow | All three | 39.6 | 25.03 | 30.76 | 35.80 | 24.20 | 4.70 | 780.6 |
| Meadow | Restored | 60.9 | 16.24 | 20.54 | 26.85 | 16.20 | 0.00 | 746.6 |
| Meadow with temporal upscaling | Raster | 109.9 | 9.07 | 10.93 | 13.12 | 8.85 | 0.00 | 681.9 |
| Meadow with temporal upscaling | All three | 74.6 | 13.38 | 16.05 | 19.98 | 12.49 | 2.19 | 703.7 |
| Meadow with temporal upscaling | Restored | 109.6 | 9.20 | 10.87 | 14.68 | 8.64 | 0.00 | 690.0 |

Medieval Village stayed inside the 16.67 ms p95 budget with all three effects.
Meadow needed temporal upscaling for that target on this machine. Inspect fine
foliage at native resolution before choosing a scale. The benchmark checks
restoration at every pose and records residual pixel differences. The separate
device fallback check disables Vulkan ray queries on the same GPU. Independent
non-RT hardware and matched HDRP renders remain unverified.

## Earlier Stage 2 verification

The Release player ran on an RTX 3060 with driver 616.92. Each run used native
1920 × 1080 at 4× MSAA, uncapped, offscreen and without validation. Each scene
warmed for 120 frames before 600 measured updates. GPU medians came from a separate
replay. A second process repeated each project. Both runs kept the original scene
settings. The optional Stage 2 effects were measured separately.

| Scene | FPS | P50 ms | P95 ms | Repeat P95 ms | Final P95 ms | P99 ms | GPU median ms | Peak allocated MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Courtyard | 98.6 | 10.20 | 12.37 | 12.20 | 11.90 | 13.54 | 8.91 | 576 |
| Water | 107.4 | 8.87 | 11.80 | 12.33 | 12.49 | 12.40 | 8.74 | 628 |
| Stylized | 127.0 | 7.76 | 9.72 | 11.02 | 10.74 | 10.96 | 7.83 | 555 |
| Reflections | 151.8 | 6.27 | 8.01 | 8.30 | 8.39 | 11.33 | 6.00 | 576 |
| Motion | 125.6 | 7.64 | 9.81 | 10.28 | 10.00 | 10.32 | 7.59 | 555 |
| Lights (103 point lights and one sun) | 77.5 | 12.90 | 14.82 | 15.91 | 19.02 | 21.66 | 12.61 | 640 |
| Bounce | 153.7 | 6.33 | 8.51 | 8.35 | 8.31 | 8.85 | 5.67 | 914 |
| Interior | 157.0 | 6.01 | 8.36 | 8.33 | 8.45 | 9.25 | 5.78 | 914 |
| Fox | 255.5 | 3.60 | 4.87 | 4.90 | 4.96 | 5.15 | 3.40 | 551 |

The first two runs preceded a change to release unused attachments. Except for
the repeat and final P95 columns, values describe the first run. The allocator
peak includes resources still in flight. In those two runs all nine scenes met
the 16.67 ms P95 target. Across 10,800 frames, 58 took longer, including 43 in Lights.

The final build matched all 18 reference captures. Eight scenes met the target.
Lights reached 19.02 ms P95 with 40 of 600 frames above 16.67 ms. Its separate
GPU replay measured 14.24 ms P95. Three further runs of Lights in isolation
measured 14.86, 14.98 and 14.85 ms P95, with 14 of 1,800 frames above the
target. Their captures matched the full run. The source of the intermittent
spikes during the full sequence is still unconfirmed.

A Vulkan specialization constant removes unused lighting code on ordinary views.
Courtyard's median GPU time fell from 11.43 ms to 8.91 ms on the first run.
Both captured poses in all nine scenes matched the initial Stage 2 implementation
and the repeat exactly. Earlier Stage 1 materials can differ slightly due to
energy compensation.

The editor, loose and packed showcase exports passed separate Vulkan validation.
The shader cache check measured 4.01 s for a cold PBR compile and 45 ms for a
cache hit. The validation driver exercised fallback configurations on the same
GPU. These results cover Lightsteam on one device. An independent comparison
with another renderer and a second hardware configuration remains open.

See the [comparison procedure](../tools/Standard3DBenchmark/README.md#stage-2-comparisons)
to repeat these runs or capture individual settings.

### Stage 2 effect costs

The final attachment cleanup was checked with 34 Courtyard comparisons. Each case
uses 48 warmup frames, 60 measured frames and two capture positions. The settings
below use their own matched baselines. GPU changes are differences between medians.
Changes in P95 over short runs can reflect scheduling noise. Use longer runs before
choosing the settings for a game.

| Setting | Before P95 ms | Enabled P95 ms | Restored P95 ms | GPU change ms |
| --- | ---: | ---: | ---: | ---: |
| GTAO | 11.12 | 14.26 | 11.24 | +3.21 |
| Sun contact shadows | 11.85 | 14.58 | 11.55 | +2.98 |
| PCSS | 11.52 | 14.14 | 11.67 | +1.75 |
| Screen reflections | 11.29 | 14.78 | 12.02 | +2.74 |
| Realtime probe | 11.56 | 16.29 | 11.43 | +3.23 |
| Planar reflection | 11.75 | 14.04 | 11.38 | +1.96 |
| Volumetric fog | 11.68 | 15.77 | 11.64 | +4.83 |
| Dynamic diffuse GI | 11.80 | 16.95 | 11.86 | +1.30 |
| Clear coat | 11.68 | 12.21 | 12.11 | +0.55 |
| Parallax and height normals | 11.67 | 14.78 | 12.10 | +2.48 |
| Glass | 12.10 | 13.90 | 11.59 | +2.30 |
| Outdoor combination | 11.95 | 18.62 | 12.54 | +7.17 |
| Dynamic resolution, finishing at 1440 × 810 | 12.24 | 8.75 | 12.12 | −4.14 |
| Temporal upscaling from 1440 × 810 | 11.77 | 7.78 | 13.63 | −4.53 |

Outdoor combines GTAO, contact and soft shadows, shadow caching, local exposure,
atmospheric sky, clouds and volumetric fog. The last two rows reduce internal
resolution while preserving 1920 × 1080 output. Temporal reconstruction replaces
MSAA. Compare the output images before deciding whether those savings are useful.

All 68 restored images matched their baselines exactly. Dedicated GPU passes and
live attachment memory returned to baseline. The allocator can keep reusable
resources, including the built-in sky texture and light cluster storage. Switching
off dynamic resolution returned to 354.8 MiB of live attachments after using
239.2 MiB at reduced resolution.

## Reference techniques

Start with Unity's [render pipeline comparison](https://docs.unity3d.com/6000.0/Documentation/Manual/choose-a-render-pipeline.html)
and [URP performance and profiling guide](https://docs.unity.com/en-us/engine/6000.0/manual/analysis/graphics-performance-profiling/in-urp).
For the baseline, see Unity's [material detail maps](https://docs.unity.com/en-us/engine/6000.0/manual/materials-and-shaders/built-in/shaders-in-universalrp/reference/lit-shader),
[decals](https://docs.unity.com/en-us/engine/6000.0/manual/visual-effects/decals/renderer-feature-decal/decal),
[opaque color and depth textures](https://docs.unity.com/en-us/engine/6000.0/manual/render-pipelines/universal-render-pipeline/urp-reference/universalrp-asset),
[SSAO inputs](https://docs.unity.com/en-us/engine/6000.0/manual/lighting-overview/lighting/shadows-in-urp/post-processing-ssao/ssao-renderer-feature-reference)
and [anti-aliasing choices](https://docs.unity.com/en-us/engine/6000.0/manual/render-pipelines/universal-render-pipeline/anti-aliasing).

Unity documents [forward rendering and motion vectors](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/HDRP-Asset.html),
[baked probe volumes](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/probevolumes-concept.html)
and the [reflection hierarchy](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/reflection-understand.html).
Epic describes [dynamic indirect lighting](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-global-illumination-and-reflections-in-unreal-engine)
and [temporal reconstruction](https://dev.epicgames.com/documentation/en-us/unreal-engine/temporal-super-resolution-in-unreal-engine).
Use these as visual and technical references. Replicating Lumen, Nanite or a path tracer
is outside this roadmap.
