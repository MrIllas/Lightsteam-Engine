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
| Materials | [GGX metallic/roughness PBR](../Source/ShaderLighting.h), normal, occlusion and emission maps, Lit, Cel and custom surfaces | Rough metals and small highlights need better filtering. New materials start on Lit. |
| Indirect light | Ambient color or sky irradiance, prefiltered panorama and two imported box-projected reflection maps per skybox | A lit wall cannot bounce its color onto a character. A moving object is missing from static reflections. |
| Shadows | Three sun cascades, point and spot maps, depth bias and filtering | A [16-tile atlas](../Source/Graphics.h) can run out of space. A point light needs six tiles. |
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
   [material textures](../Source/ShaderSurfaces.h). Preserve authored UVs, use separate
   bake coordinates where needed and store the atlas, scale and offset per renderer.
2. **Keep direct light and shadows live.** Bake indirect bounce, emissive contributions
   and sky light weighted by visibility. Store linear diffuse irradiance divided by π,
   before applying the receiving material's albedo. Apply that factor once across baking
   and import. Valid lightmaps or probes replace ambient or sky diffuse in
   [shared lighting](../Source/ShaderLighting.h). Keep specular reflections separate.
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

Treat these as an unranked backlog. Choose a feature when a game has a visible need and
a representative scene can demonstrate the gain within budget. Keep each option off by
default and expose it in the relevant camera, lighting or material settings. A project
can adopt one feature without switching pipelines or converting materials.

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

Compare dynamic global illumination (GI), such as probe-based diffuse GI, against the
phase 5 bake. Test moving lights, emissive objects and changing geometry. Consider hardware
ray-traced reflections only where they materially improve the result within budget. Retain
a working raster path on devices without ray tracing.

**Check** image quality, update latency, leaks, GPU memory and sustained frame times on
the same camera path. Keep every stage on the same Forward+ renderer. Deferred rendering
is permanently out of scope.

## Target frame order

The [Standard pipeline](../Source/StandardPipeline.cpp) requests the work for a view.
[Camera composition](../Source/CameraRendering.cpp) owns the camera order and final output.
The [Vulkan backend](../Source/Graphics.cpp) owns targets, synchronization and retirement.

| Order | Stage 1 work when requested | Optional additions in Stage 2 |
| --- | --- | --- |
| 1 | Cull, choose levels of detail and schedule shadow updates | Refresh selected reflection probes and cached shadows |
| 2 | Supply depth on demand. Reconstruct normals or render them when needed. Produce motion only for temporal consumers. | Supply roughness and hierarchical depth for SSR |
| 3 | Build light clusters and evaluate SSAO when enabled | Substitute GTAO, evaluate contact shadows and update dynamic GI |
| 4 | Draw the sky before geometry and shade opaque surfaces and decals with Forward+, indirect light and reflections | Include advanced materials, area lights and atmospheric sky |
| 5 | Apply height fog. Provide completed opaque color and depth on request, then draw sorted, fogged transparencies. | Resolve SSR and integrate volumetrics before the color snapshot |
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
