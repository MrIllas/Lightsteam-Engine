# Standard 3D graphics roadmap

**Proposal.** Keep Vulkan and clustered Forward+. First make a newly created Standard 3D scene
look convincing under ordinary daylight. Then tackle the two cases that expose the largest
gaps in the current renderer — light bouncing through an interior and fine detail moving
across the screen.

This plan covers Standard 3D. The [shared rendering plan](RenderingAndShadingPlan.md) covers
the engine architecture and Polyx. Keep the two camera modes, existing scene appearance and
custom HLSL workflows intact. No additional rendering profile or Shader Graph is needed.

## Where we start

| Area | Available today | What the player still sees |
| --- | --- | --- |
| New scenes | [Default camera](../Source/Camera.h), one [directional light](../Source/SceneFormat.cpp) and ambient color | No environment map, shadows, tone mapping or anti-aliasing by default. The [showcase](../Source/ProjectCreation.cpp) explicitly configures more lighting. |
| Materials | [GGX metallic/roughness PBR](../Source/ShaderLighting.h), normal, occlusion and emission maps, Lit, Cel and custom surfaces | Rough metals and small highlights need better filtering. New materials start on Lit. |
| Indirect light | Ambient color or sky irradiance, prefiltered panorama and two imported box-projected reflection maps per skybox | A lit wall cannot bounce its color onto a character. A moving object is missing from static reflections. |
| Shadows | Three sun cascades, point and spot maps, depth bias and filtering | A [16-tile atlas](../Source/Graphics.h) can run out of space. A point light needs six tiles. |
| Image stability | FXAA or MSAA, generated motion shader pass | No complete previous-frame camera, object and bone history for temporal reconstruction. |
| Post-processing | HDR intermediate, exposure and histogram adaptation, tone mapping, bloom, basic grading and custom effects | Limited local grading, depth and atmospheric effects. Output is SDR. |
| Scale | Frustum culling, instancing, static mesh levels of detail and mipmaps | Dense environments need occlusion culling, texture streaming and better filtering at grazing angles. |

See [rendering internals](Vulkan.md) and [existing validation results](RenderingValidation.md).
The targets below are future work. Existing showcase timings do not predict performance with
these features enabled.

## Delivery order

### 1. Improve the first scene and existing materials

- Give **new Standard 3D scenes** a neutral HDR environment, a shadowed sun, calibrated
  exposure, tone mapping and a supported anti-aliasing option. Keep the settings editable.
  Make PBR the initial choice for new Standard materials. Preserve explicit imports, existing
  projects, Lit and all artist-selected shaders.
- Improve environment specular response with a preintegrated BRDF lookup and energy
  compensation. Filter specular highlights and enable anisotropic texture filtering where
  supported. Check texture color spaces, normal maps, cutouts and alpha coverage in mipmaps.
- Fix masked Unlit imports, light ramp endpoints, transparent camera grading, unnecessary
  camera stack fallbacks and culling bounds for displaced surfaces. Use the context lighting
  helpers in the explicit shader template.

**Check** a new project and a previously saved project side by side. Inspect a metal and
roughness chart, angled floor, foliage cards, moving water and an empty camera overlay. Compare
the Game view with an exported player and verify the old project still looks the same.

### 2. Supply the frame data later effects need

Add optional depth, normals, roughness, motion vectors and a hierarchical depth buffer.
Generate matching coverage for alpha clipping and vertex deformation. Keep previous transforms,
bones, instance identities and deformation time for each rendered view. Invalidate history on
camera cuts, incompatible resizes and view changes. Keep previews, texture cameras and gameplay
independent. Only allocate targets a camera actually consumes.

Add debug views for these buffers, light clusters, shadow tiles, indirect lighting and
reflections. Record GPU time and memory per pass alongside total frame time.

**Check** that a static camera and static mesh report zero motion. Pan, animate, teleport,
resize and switch cameras. Check occluded surfaces and verify that an editor preview never
advances gameplay history.

### 3. Ground objects in the scene

Implement ground-truth ambient occlusion (GTAO) for indirect lighting and short contact
shadows for direct light. Prioritize visible lights when allocating the atlas, vary tile sizes,
cache unchanged casters, tune cascade coverage and bias, and offer contact-hardening soft
shadows (PCSS) at higher quality.

**Check** feet, thin leaves, corners, cascade transitions and moving lights under atlas pressure.
Watch for floating shadows, acne, popping, halos and double darkening from material occlusion.

### 4. Stabilize the image in motion

Add projection jitter, history reprojection, rejection for newly visible pixels, neighborhood
clamping and temporal anti-aliasing (TAA). Then add temporal upscaling and dynamic resolution.
Keep FXAA and MSAA available. Composite screen UI at output resolution.

**Check** slow and fast pans across thin rails, foliage, bright highlights, moving characters
and transparent particles. Compare against native resolution. Record ghosting and loss of detail.

### 5. Bake bounced lighting

Generate or validate non-overlapping lightmap UVs and pack charts with padding. Bake diffuse
global illumination (GI), emissive contributions and sky occlusion for static geometry. Sample
irradiance probe volumes on moving actors. Track invalidated bakes and package their textures
and probe data with the scene.

**Check** a sunlit room with a colored wall and a character passing through a doorway. Look
for color bleed, dark enclosed spaces, seams, light leaks and abrupt changes across probes.

### 6. Reflect the local scene

Capture and filter reflection probes in the editor. Blend overlapping volumes and budget
runtime updates. Add screen-space reflections (SSR) with roughness-aware filtering. Fall back
to local probes and then the sky for offscreen or unreliable hits. Offer planar reflections
for selected mirrors and water surfaces.

**Check** polished and rough surfaces as the reflected object leaves the screen. Verify
smooth probe transitions, stable exposure and bounded capture cost with multiple cameras.

### 7. Light outdoor spaces and interiors

Define world scale and physical light units, color temperature and area lights. Connect the
sun, procedural sky, atmospheric scattering, environment lighting and exposure. Start with
height fog, then add volumetric fog, light shafts and clouds as independently scalable effects.

**Check** dawn, noon, backlit haze and transitions from daylight to a room. Time the sky and
fog separately. Verify that sky lighting updates follow changes to the visible sky.

### 8. Expand surface shading

Add detail maps, height and parallax mapping, decals, clear coat, anisotropy, fabric sheen,
subsurface scattering, transmission and refraction as projects need them. Expose shared
functions through [Lightsteam.hlsl](../Resources/Docs/Assets/Shaders.md). Keep ordinary PBR
inexpensive and limit shader variants to combinations with a measured benefit.

**Check** paint, brushed metal, skin, cloth, glass and wet stone under the same lighting.
Verify custom surface shaders in depth, shadow, motion and selection passes.

### 9. Finish the camera controls

Improve filmic tone mapping and HDR bloom. Add white balance, lift/gamma/gain, color grading
lookup tables, local exposure and blended volumes. Add depth of field, motion blur, grain,
lens distortion and chromatic aberration as optional camera effects.

**Check** exposure changes at windows, moving foreground silhouettes and overlapping volumes.
Preserve transparent coverage and keep UI, captions and camera overlays sharp.

### 10. Evaluate dynamic lighting

Compare dynamic diffuse GI, such as a probe-based DDGI implementation, against the baked
reference. Test moving lights, emissive objects and changing geometry. Consider hardware
ray-traced reflections only where they materially improve the result within budget. Retain
a working raster path on devices without ray tracing.

**Check** image quality, update latency, leaks, GPU memory and sustained frame times on
the same camera path. Revisit deferred shading or virtualized geometry only if profiling
identifies a bottleneck that the current architecture cannot address.

## Target frame order

The [Standard pipeline](../Source/StandardPipeline.cpp) requests the work for a view.
[Camera composition](../Source/CameraRendering.cpp) owns the camera order and final output.
The [Vulkan backend](../Source/Graphics.cpp) owns targets, synchronization and retirement.

1. Collect visible objects, choose levels of detail and schedule shadow updates.
2. Produce needed depth, normals, roughness and motion. Build hierarchical depth.
3. Build light clusters, calculate ambient occlusion and prepare indirect lighting.
4. Shade opaque surfaces with Forward+ and draw the sky.
5. Resolve reflections, integrate atmosphere and fog, then draw transparent surfaces.
6. Reconstruct the image, apply camera effects and tone mapping, then composite UI.

This is a dependency order. Combine or skip work when a view can reuse a result. Keep
transparent lighting conservative where opaque depth does not describe the visible surface.

## Performance and acceptance

Target the RTX 3060 at 1920 × 1080. Aim for a warmed **95th-percentile frame time of
16.67 ms or less** and pursue **8.33 ms** where quality allows. These are engineering goals.
Keep game VSync and frame limits separate from uncapped benchmark settings.

- Use the same camera paths, meshes, texture sets, exposure and lighting for comparisons.
  Include an interior, outdoor foliage, moving actors, reflective objects and a dense
  many-light scene. Use high-quality reference assets at consistent scale.
- Capture stills and motion sequences before and after each phase. Record the build,
  GPU driver, settings, internal and output resolutions, CPU and GPU timings, frame-time
  p50/p95/p99, stutters and peak memory. Measure cold shader compilation separately.
- Benchmark a warmed Release player with validation off. Run [correctness checks](Testing.md)
  separately with Vulkan validation on. Check editor, loose and packed builds.
- Profile every phase. Add GPU visibility and indirect draws, hierarchical occlusion,
  automatic mesh LODs, animation LODs, asynchronous uploads, BC5/BC7 compression and
  budgeted mip streaming as scene complexity grows. Keep device fallbacks.
- Compare the same content in HDRP or UE5 when reference captures are available. Record
  differences in settings and assets. Similar still images alone cannot establish parity.

## Reference techniques

Unity documents [forward rendering and motion vectors](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/HDRP-Asset.html),
[baked probe volumes](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/probevolumes-concept.html)
and the [reflection hierarchy](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/reflection-understand.html).
Epic describes [dynamic indirect lighting](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-global-illumination-and-reflections-in-unreal-engine)
and [temporal reconstruction](https://dev.epicgames.com/documentation/en-us/unreal-engine/temporal-super-resolution-in-unreal-engine).
Use these as visual and technical references. Replicating Lumen, Nanite or a path tracer
is outside this roadmap.
