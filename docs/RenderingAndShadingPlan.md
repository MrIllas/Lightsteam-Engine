# Lightsteam rendering and shading plan

**Implementation in progress** · [Tested features, benchmarks and remaining work](RenderingValidation.md)

This roadmap starts from `Lightsteam-Polyx` at `5187fa4` and supersedes the standalone Polyx
proposal. Use [Rendering internals](Vulkan.md) and the [shader manual](../Resources/Docs/Assets/Shaders.md)
for the available interfaces. The milestones below include planned features and release criteria.

## Direction

Build **one Vulkan renderer** with clustered Forward+ lighting, programmable materials, a render
graph and native Polyx sampling. A game can use physically based materials, hand-painted surfaces,
cel shading and pixel art in the same scene. Cameras decide how to sample and present that scene.
Materials decide how surfaces respond to light. The graph schedules only the work each view needs.

Keep the current forward path for existing games and as a compatibility option. Forward+ lets
opaque and transparent materials share local light lists while retaining different lighting
models. A deferred renderer would require a common stored surface representation and an additional
path for blended objects. Revisit that investment if measurements in scenes with many lights justify it.
Polyx can store surface data in selected passes without requiring every game to write a G-buffer.

**Shader authoring.** Game authors write HLSL using templates, a shared function library and
material properties exposed in the Inspector. Shader Graph is permanently out of scope.

**First demonstration.** Show the same rig and weapon at 12 FPS in a smoothly panning orthographic
Polyx world and at 60 FPS in a standard inventory portrait. Keep the HUD sharp and clicks aligned
with the displayed world. Changing the portrait or opening a preview must leave gameplay unchanged.
Prove this with Lit and Unlit before expanding the lighting and post stack.

[Roadmap](#delivery-roadmap) · [Profiles](#profiles-and-art-direction) ·
[Frame graph](#frame-architecture) · [Assets](#textures-meshes-and-import) ·
[Shaders](#shaders-and-materials) · [HLSL library](#game-shader-library) ·
[Lighting](#lighting-and-shadows) ·
[Post-processing](#image-quality-and-post-processing) · [Scale](#scene-scalability) ·
[Native Polyx](#native-polyx) · [Orthographic](#orthographic-polyx) ·
[Texel splatting](#polyx-with-texel-splatting) · [Verification](#release-checks)

## Delivery roadmap

The numbers give the recommended delivery order. The dependencies apply to individual features
within a phase. For each feature, ship its editor controls, scripting API, persistence, export and
regression checks together. Verify the same scene in the editor and a player at every phase.

| ID | Deliverable | Needs | Evidence to advance |
| --- | --- | --- | --- |
| 0 | Baseline and correctness | Current checkout | Capture reference frames and timings. Fix reproduced defects in existing paths, pass regression tests and record [budgets](#performance-and-reliability). |
| 1 | Shared renderer and cameras | 0 | Route all views through profiles, exact mapping, ordered passes and owned targets. Sample a color target, check mixed viewports and verify zero Polyx allocations in Standard. |
| 2 | Mesh, texture, material and HLSL foundations | 0 for import, 1 for pass integration | Reimport a mapped rig, verify splits, mips and compression. Ship typed overrides, shared coverage, Lit, Unlit and the first library helpers. Reload and export a custom surface on the existing lights. |
| 3 | Native orthographic Polyx alongside Standard | 1 for the first demonstration, 2 for extended surfaces | Pass the two-view rig test, pan, zoom, picking and HUD checks. Add depth, normals and IDs as needed to demonstrate cel bands, selective ink and two fading walls. |
| 4 | Forward+, PBR, HDR and environment lighting | 1 and relevant parts of 2 | Compare 33+ lights with an all-light reference, including transparent objects and overflow. Show mapped PBR, HDR with manual exposure and tone mapping, image-based lighting and local reflections. |
| 5 | Dynamic shadows and core post-processing | 1–2 for first shadow, 4 for lighting integration and HDR post | Prove a directional shadow first. Test cascades, spots, points and cutouts with clustered and fallback light lists. Verify bloom, grading, automatic exposure, FXAA and MSAA with sharp UI. |
| 6 | Stylized families, custom passes and material authoring | 2 for surfaces, 4–5 for integrated examples | Add Toon, Flat, VertexLit and MatCap independently. Author water, outlines, a compute texture and a full-screen effect using only project files and the library. |
| 7 | Scene scale and streaming | 1–2 | Measure instancing with unique overrides, mesh LOD, occlusion, mip residency and pipeline warm-up independently. |
| 8 | Polyx texel splatting in both projections | 1, capture data from 2 and instanced draws from 7 | Compare a single static probe with low-resolution rasterization first. Justify each additional capture, verify motion and disocclusion, then repeat with 4–5 enabled. |
| 9 | Baked GI, advanced surfaces and effects | Per feature below | Verify baked bounce and moving receivers for GI. Assess each material or effect independently with its fallback and cost. |
| 10 | Extended text authoring tools and release verification | Each feature selected for release | Verify shader discovery and diagnostics, migration, mixed views, supported limits, packed and loose players and performance against agreed budgets. |

**Parallel delivery.** Start import work alongside phase 1. Prototype the orthographic camera with
existing materials and a single sampled image as soon as the view mapping is ready. Lighting,
post-processing, batching and stylized shading can use the relevant shared interfaces as they land.
Run the single-probe experiment as soon as instanced quads and capture attachments exist. Neither
Standard nor orthographic Polyx depends on that experiment.

**Phase 9 is a set of independent releases.** Baked indirect light needs UVs and lighting inputs.
Advanced surfaces need the PBR model. Temporal AA and motion blur need motion vectors, history and
the post stack. Ambient occlusion, reflections, lens effects and volumetrics each request their own
inputs. The light baker has no role in enabling these effects. Add each feature when a reference
scene demonstrates its value within budget.

## Starting point and compatibility

| Evidence at `5187fa4` | Change to protect existing games |
| --- | --- |
| [Graphics](../Source/Graphics.cpp) uses Vulkan 1.3, dynamic rendering, VMA, two frames in flight, one RGBA8 color target and discarded D32 depth. | Preserve device selection and the simple path. Negotiate new formats, compute and sampling features per profile. |
| [Renderer](../Source/Renderer.cpp) selects up to 32 lights per camera, prioritizing directionals then camera distance on overflow. [Lit](../Source/BaseShaders.h) loops separately for diffuse and Blinn–Phong specular. | Preserve Lit values and old shader bindings. Add clustered variants and explicit PBR conversion. |
| [Mesh import](../Source/MeshImporter.cpp) primarily maps base color or diffuse. [Graphics data](../Source/Graphics.h) provides position, normal and UV0. | Version imported geometry and offer a deliberate material upgrade. Preserve source identity and overrides. |
| [Shader reflection](../Source/ProgramReflection.cpp) restricts inputs, texture types and color output. [Shader format](../Source/ShaderFormat.cpp) accepts a single program. | Read existing assets as one forward pass. Opt new shaders into expanded layouts and graph resources. |

Start by testing the source-level risks. Treat each as a hypothesis until reproduced.

- Compare a mirrored and a regular mesh under backface culling, including normal maps. Account for
  transform handedness in winding and tangent orientation.
- Render a known linear ramp, semi-transparent mesh and camera portrait through Game, UI, feeds,
  captures and both supported UNORM and sRGB presentation paths. Check for double encoding,
  missing coverage and unexpected clear alpha.
- Try an integer texture declaration with a normalized color view, a wrong C# setter on an unlisted
  uniform, and a material texture absent from Inspector properties. Check compile diagnostics,
  runtime binding and exported dependencies.
- Change only the embedded `Lightsteam.hlsl` in a test compiler build. Compare clean and cached
  results. Repeat with a transitive project include once phase 2 supports it.

Keep a reference capture from before each fix and a passing test for the corrected behavior.
For risks that need new features, test the current subset now and assign the full check to its
owning phase, such as tangent handedness in phase 2. Record intentional baseline changes.

## Profiles and art direction

Resolve the project default, then the camera override, then the device quality budget. The project
may supply an ordered effect stack and a default material for new assets. Changing a profile leaves
existing material assignments intact. A material can opt into a view-specific surface override.
Quality tiers control cost such as shadow resolution, distance, sample count, texture residency
and probe updates. Keep palette choices, ink rules and logical pixel size under artist control.

| Rendering mode | Camera behavior |
| --- | --- |
| Standard 3D | Full-resolution output by default, with optional MSAA, tone mapping and post effects |
| Polyx | Texel splatting defaults to on in both projections. Orthographic views keep their grid, smooth or stepped pan and point sampling. Perspective views use a low-resolution grid when splatting is off. |

Use material shaders for art direction. A single view can mix Lit, PBR, Toon, Flat, VertexLit,
MatCap, Unlit and custom shaders. Inherit uses the project, profile asset or camera choice.
Switching sampling modes preserves material lighting. The renderer override is available
to shaders that explicitly read `GetSurfaceStyle()`. Keep color reduction off by default.

Keep **projection**, **render destination**, **sampling** and **material shading** independent.
`Camera.RenderMode` already selects main, always-on or texture output. Preserve that meaning.
A profile can request Standard or Polyx sampling. Polyx selects the grid for orthographic views
and supports per-camera texel splatting in both projections. A standard camera can also be orthographic. Missing
settings in old projects resolve to Standard. Show the requested profile, effective settings,
estimated resources and any fallback in the Inspector.

## Frame architecture

```mermaid
flowchart TD
    S[Simulation and animation clocks] --> C[Immutable scene snapshot]
    C --> V[Resolve profiles, view mappings and visual poses]
    V --> M[Visibility, material overrides and pass inputs]
    M --> B[Feed dependencies, LOD, batches and shadow coverage]
    B --> L[Light lists and optional shadow maps]
    L --> F[Standard forward or clustered shading]
    L --> O[Polyx padded orthographic raster]
    L --> P[Polyx probe capture and forward eye shading]
    P --> D[Project quads and resolve camera depth]
    D --> A[Forward foreground and transparency]
    F --> E[Effects for each compatible camera group]
    O --> I[Grid effects, ink and nearest upscale]
    A --> E
    I --> K[Composite ordered camera regions]
    E --> K
    K --> H[Screen UI at output resolution]
    H --> R[Publish feed or present]
```

This shows the data flow. The graph can omit unused nodes or split them into several passes.
Depth-based light pruning consumes a prepass for that actual view. A standard-only legacy stack
can draw directly to its target. Screen UI belongs to screen destinations. Texture cameras retain
their update schedules and explicit UI content.

### Render graph contract

A pass declares the resources and subresources it reads or writes, their extent, sample count,
format, intended use and clear, load, store or resolve behavior. Start with an ordered pass list
on one graphics queue. Import the swapchain, feed images and persistent histories explicitly.
Reject undefined inputs and illegal feedback. Derive barriers and lifetimes from declared uses.

Work backwards from presentation, scheduled feed publications, captures, readbacks and history
writes needed by future frames. Keep these outputs even without a same-frame reader. Remove only
passes that contribute to none of them. A manual feed requested this frame must still be readable
next frame. Expose inputs, outputs, timing and memory per pass. Pool transient images first.
Consider aliasing only under measured memory pressure and validate non-overlapping lifetimes.

Offer project pass insertion before and after opaque rendering, before transparency, before and
after tone mapping, and before the screen UI. Declare the color space and resolution at each
hook. A pass that requires unavailable scene data must request its producer or report why it
cannot run. Keep private engine resources behind named inputs and outputs.

### Runtime and editor boundaries

Keep [Application and Module lifecycles](Architecture.md) intact. Profiles and effect stacks are
versioned Resource assets. Camera, Light and Mesh Renderer components hold references and local
overrides. Window classes own editing and diagnostic controls. Keep the player independent of
editor windows. Put any third-party integration in engine-owned utilities under Tools.

The shared renderer owns pass scheduling. Let runtime C# select a profile, set a camera override,
adjust exposure or an effect parameter and query effective quality and timing through typed
handles. Avoid exposing raw Vulkan objects. Store transient adjustments in the Play copy. Allow
explicit edits to shared assets through the normal editor undo and save workflow.

### Ownership and pass scheduling

| Owner | Proposed responsibility |
| --- | --- |
| [Camera settings](../Source/CameraSettings.cpp) and [Camera component](../Source/ComponentCamera.cpp) | Validate and serialize profile references and overrides. Keep the authored lens and transform unchanged. |
| [Camera binding](../Source/ModuleCamera3D.cpp) and [camera stacks](../Source/CameraRendering.cpp) | Derive one immutable view description per camera, frame and destination. Include the real pose, draw lens, output and content rectangles, source crop, grid basis and inverse mapping. |
| [Renderer](../Source/Renderer.cpp) | Collect one simulation snapshot. Reuse visual poses by sample time, derive per-view draws, cull conservatively and schedule material variants. Keep `RenderScene` reusable across views. |
| [Renderer module](../Source/ModuleRenderer3D.cpp) | Own persistent view resources and probe histories keyed by scene generation, camera token, destination and preview context. Release them on teardown, camera removal or mode change. |
| [Graphics](../Source/Graphics.cpp) | Own Vulkan images, descriptors, command recording, transitions and fence-based retirement. Accept pass attachment descriptions. Keep editor and Polyx policy outside this layer. |
| [Shader manager](../Source/ShaderManager.cpp) and [materials](../Source/Material.cpp) | Resolve compatible surface, capture and conventional variants. Share light and material inputs across techniques. |

Move planning above the target currently opened around `Renderer::DrawStack` in
[Game and player](../Source/ModuleRenderer3D.cpp), [feeds](../Source/CameraRendering.cpp),
[Ember captures](../Source/EmberCapture.cpp), the [Scene camera preview](../Source/WindowScene.cpp)
and the [Timeline monitor](../Source/WindowTimeline.cpp). The backend rejects nested targets.
The graph owns rendering scopes. The camera stack owns visual order. Keep the free Scene view,
Timeline copy and isolated captures independent of live histories and feed publication.

1. Resolve the profile and fitted rectangle first. Discover feed dependencies from the effective
   materials, renderer overrides, globals, custom passes and canvases using actual padded or probe
   visibility. Cyclic feeds read the previous images until every member has drawn.
2. Record private captures and resolves outside the destination's active rendering scope. Use
   separate read and write images for effects that sample prior color. Render world-space UI and
   depth-tested gizmos with the relevant world depth.
3. Compose camera regions by depth and viewport. Preserve the existing order for equal depths. Keep
   compatible depth-sharing cameras on one raster grid through their last depth consumer. Resolve a
   shared grid once.
4. For separate viewports or a color-only overlay, composite only the affected rectangle. Honor
   solid, sky, depth-only and preserve clears. An incompatible overlapping `Preserve` stack needs
   depth reprojection or matching view mappings. Initially flag it in the Inspector and retain the
   standard path for that connected stack, with a visible diagnostic. Never reuse unrelated depth
   silently.
5. Draw screen canvases once at output resolution. Publish the final image to the Game panel,
   texture feed, capture or player. Keep full-resolution text out of world pixelation by default.

**One publisher per target.** A scheduled camera stack or [Texture Canvas](../Source/ModuleUI.cpp)
can own a Render Texture. For an explicit overlay, compose the canvas after the camera stack and
publish once. Diagnose independent writers targeting the same image before drawing. Test the
conflict, the overlay, interval updates, a delayed manual read and a two-feed cycle.

**Coverage and blending.** Write coverage or premultiplied alpha for private layers and transparent
Render Textures. Current mesh draws normally mask out alpha in `Graphics::DrawOptions`. Preserve
opaque output semantics. Render destination-dependent operations such as Multiply against the
actual destination at their ordered position, or sample a copy of it in an equivalent composite.
Multiplication over transparent black destroys the result. Report incompatible layer combinations.
Test a cutout portrait and a multiply overlay over a checkerboard, including partial viewports.

### Vulkan resources and history

Preserve Vulkan 1.3 dynamic rendering, VMA allocation and the existing
[presentation synchronization](../Source/Presentation.cpp). Extend the image description with
layers, mip levels, sample count, aspect,
format, usage, view type and sampler options. Support depth-only targets, multiple render targets,
float color, integer IDs, cube faces, storage images, resolves and sampled depth. Use a scene-color
snapshot for refraction and separate inputs and outputs for successive filters.

Track image layouts and read/write dependencies per affected mip, face and aspect. For buffers,
track the written ranges consumed by each pass. The graph should express the following ordering.

| Producer | Consumer and access |
| --- | --- |
| Transfer upload | Vertex/index reads, sampled images or compute reads after the copy completes |
| Skinning compute writes | Vertex input in the first consuming depth, shadow, probe or color pass |
| Depth prepass writes | Depth attachment reads during opaque replay, plus any sampled reads for clustering or effects |
| Color output or early/late depth writes | Sampled reads in fragment or compute for edges, clusters and effects |
| Compute light lists, visibility or splat data | Shader storage reads, plus indirect-command reads when a dispatch generates draws |
| Final color writes | Texture read for UI or feeds, or transfer read for player output before presentation |

End dynamic rendering before transitioning consumed attachments. Store data only through its last
reader. Match each barrier to its actual producer and consumer. If synchronization2 is used, query
and enable it explicitly or retain the existing barrier path. Extend pipeline keys with shader
version, pass layout, vertex layout, topology, attachment formats, sample count, winding, raster,
blend, depth and stencil state. Validate descriptor lifetimes when replacing resources.

**Depth replay.** The current default `LESS` test rejects equal depth. For matching prepassed
draws, store depth, load it for color, use `EQUAL` and turn depth writes off. Require identical
positions, deformation, bias, sample locations and alpha coverage. Draw any ineligible opaque
surfaces with their normal depth state and conservative light lists after replay. Exclude them
from effects requiring unavailable prepass data. Preserve normal transparency depth rules.
Compare prepass on and off for skinned cutouts, displacement, Polyx snapping and MSAA edges.

Separate per-frame scratch storage from persistent exposure, velocity, temporal color, shadow,
reflection and splat history. Key view histories by camera, destination, scene generation and
preview context. Discard invalid history on discontinuities. Version writable history images or
wait for the last reader's fence before reuse. The current, previous and eye probes are spatial
views, independent of the two in-flight frame slots. Retire replaced resources after their final
submission and avoid per-frame device waits. Keep frame slot ownership separate from
the acquired swapchain image and presentation completion. Skip zero-sized views.

**Fallback order.** Respect the original minimum device requirements. Probe compute, format,
filtering, sample-count, storage and descriptor limits for the chosen passes. Offer a supported
reduced quality configuration when possible. Without compute, use conventional forward lights,
CPU skinning as needed and orthographic rasterization where appropriate. If splatting is unavailable,
keep the selected projection and grid and report the fallback to ordinary rasterization. Never
change the game's projection to hide a fallback. Fail export preflight for a required feature
without an allowed fallback.

## Textures, meshes and import

### Texture pipeline

Replace the single-level RGBA8 upload assumption in [TextureImporter](../Source/TextureImporter.cpp)
and Graphics. The current DDS conversion can lose information before expanding the image again at
upload. Rebuild derived assets from original sources whenever possible.

- Classify each use as sRGB color, linear data, normal, mask or HDR radiance. Keep sampler and
  interpretation per binding so the same source can serve different roles. Import floating-point
  HDR/EXR skies without clamping. Support ordinary 2D textures, cubemaps, arrays and 3D volumes.
- Generate mip chains in the proper color space, renormalize normal mips and preserve cutout
  coverage. Support point, bilinear, trilinear and anisotropic filtering with wrap, mirror, clamp,
  mip bias and explicit mip limits. Let pixel-art textures disable mips and filtering individually.
- Preserve suitable compressed mip chains to GPU memory. Select supported formats by use, such as
  BC5 normals, BC7 color and BC6H radiance, with uncompressed fallbacks. Check image usage and
  device features before selecting formats. Report resident bytes separately from file size.
- Stream large textures by mip under a project budget. Keep a complete coarse fallback resident,
  prioritize visible assets across cameras, batch staging copies and retire old views after their
  final GPU use. Pin essential UI, palette and lookup textures. Show requested and resident mips,
  upload volume, evictions and budget pressure.

**Check.** Pan over a tiled floor at grazing angles, thin foliage and a pixel-art atlas. Inspect
shimmer, cutout coverage, atlas bleeding and color. A 4096² RGBA8 base level is 64 MiB before
allocator overhead. Compare actual GPU allocation with compressed variants including every mip.

### Geometry and material fidelity

Version [MeshProject](../Source/MeshProject.cpp) data before extending the current vertex layout.
Describe streams by semantic and format. Support tangent plus handedness, vertex color, UV0, UV1
for lightmaps, further UV sets and custom attributes. Preserve defaults for old meshes. Generate
missing normals and tangents with seam-aware splits when sufficient data exists. Report degenerate
UVs and use a defined fallback when a tangent basis cannot be constructed.

Track each source vertex and all its output indices through seam splitting and reordering.
Remap every attribute, skin influence and sparse morph delta to all duplicates. Preserve this
correspondence for each LOD or explicitly transfer weights and deltas for simplified geometry.
Reject mismatched streams at import with a mesh and primitive diagnostic. Verify a mirrored UV seam
on a moving rig with an active morph through reimport, CPU and GPU deformation and both player builds.

Update [CPU deformation](../Source/Skinning.cpp), [GPU skinning](../Source/Skinning.hlsl),
its embedded SPIR-V, buffer offsets and the current 32-byte stride assumption together. Handle
nonuniform and mirrored transforms, skinning, dual-quaternion CPU fallback and morph targets.
Reuse each [visual pose](#visual-pose-ownership) across all matching views and passes.
Retain previous rendered positions only for consumers that need motion. Avoid rebuilding unchanged base
vertices, weights and indices when only morph weights change. Measure CPU and GPU paths separately.

Preserve material identity per source material and primitive. [glTF and GLB](../Source/GltfImport.cpp)
should carry base color factors and textures, metallic and roughness factors and packed channels,
normal scale, occlusion strength, emission, alpha mode and cutoff, double-sided state, texture
coordinate sets, transforms and sampler settings. Map supported FBX and DAE properties through the
engine-owned Assimp adapter. Report unsupported fields and ambiguous conversions. Reimport by
stable source identity and retain explicit user overrides. Leave vendor code untouched.

**Check.** Use two materials sharing an albedo image with different roughness, UV transforms and
alpha settings, plus a factor-only material. Compare static, mirrored, skinned and morphed versions.
Verify the normal-map Y convention after UV conversion, preserved overrides after reimport and
matching results in the player.

### Visual pose ownership

[Animation](../Source/ComponentAnimator.cpp) advances events, root motion, gameplay attachments
and physics once on the simulation clock. Derive visual samples from that immutable state. Cache
the results per rig, animation state revision and requested sample time. Views with the same sample
share deformation. A held Polyx pose and a smooth portrait may need separate skinning buffers in
one frame. Keep each alive through its final reader. Derive visible equipment, conservative bounds,
depth, shadows, outlines, picking and motion from the corresponding sample.

Make culling a read-only query. Today [culling](../Source/Renderer.cpp) writes animator visibility
and distance, which can change the next animation update rate. Aggregate detail requirements once
from designated gameplay views. Previews, shadow passes and probe faces cannot throttle or advance
gameplay. A portrait can request a finer visual sample without changing simulation detail.

## Shaders and materials

### Material models

Keep HLSL 2021, DXC and SPIR-V. Separate surface evaluation from light enumeration, shadow
visibility, environment sampling and camera presentation. Let shaders request individual light
data, custom attenuation and visibility as well as common lighting helpers. A scene can combine
these models without switching the entire camera's lighting equation.

| Built-in family | Planned behavior |
| --- | --- |
| `Lightsteam/Lit`, `Lightsteam/Unlit` | Preserve existing defaults, property names, specular and smoothness interpretation and unlit colors. Offer explicit conversion with a preview. |
| `Lightsteam/PBR` | Metallic/roughness with base color, tangent normal, occlusion, emission and alpha. Use a GGX specular distribution, visibility term and Fresnel with energy-conserving diffuse. Apply occlusion to indirect light. |
| `Lightsteam/Toon` and `Lightsteam/Polyx` material shaders | Shared bands, ramps, controlled highlights, rim, shadow thresholds and ink settings. Support constant and mapped inputs. |
| `Lightsteam/Flat`, `Lightsteam/VertexLit`, `Lightsteam/MatCap` | Face normals, per-vertex lighting or a view-oriented material capture texture. Let artists choose the cost and look per surface. |
| Custom HLSL | Author a surface that reuses lighting, or supply explicit vertex, fragment, full-screen and compute passes. Keep unlit and hand-painted work free of forced lighting. |

After testing the base PBR model on dielectric and metal spheres, add clear coat, anisotropy,
subsurface scattering and height/parallax as separately enabled features. Define the extra texture
and lighting cost of each. Compare roughness sweeps under a direct light and a calibrated sky.
Check neutral diffuse under uniform illumination, black metal without incoming light, emissive
values above one and grazing highlights. Check alpha-masked leaves in both color and shadow maps.

### Game shader library

Give game authors one familiar entry point, `#include "Lightsteam.hlsl"`. A shader should be able
to light a surface, find the sun or iterate nearby lamps without knowing which buffers, cluster
indices or shadow atlas the engine uses. Use the same functions in new built-ins and project
templates so the examples stay representative.

**Existing contract.** The [embedded library](../Source/BaseShaders.h) already provides transforms,
`GetLightCount()`, `GetLight(index, position)`, `GetAmbientLight()`, `ShadeDiffuse(position, normal)`
and `ShadeSpecular(position, normal, smoothness)`. Preserve these signatures, their layout and their
results in legacy programs. Legacy `Light.color` includes intensity, distance and cone falloff.
`ShadeDiffuse` already includes ambient. Existing shaders retain their original 32-light limit.

**Proposed interface.** Opt a new shader into the extended layout in its pass declaration. The
surface template supplies a `LightingContext`. A custom fragment pass can build it once with
`GetLightingContext(positionWS, normalWS, pixelPosition)` using world position, a unit world
normal and raster `SV_Position.xy`. The engine supplies the receiver mask, projection, viewport
origin and extent. Use the active raster grid, including padding or a probe face. A probe compute
pass supplies its face texel and reconstructed world data. A vertex pass uses a conservative
object light list. Select the backend at compilation for each pass.

| What the author needs | Proposed call | Result |
| --- | --- | --- |
| Light a painted surface | `ShadeDiffuse(context)` | Linear diffuse lighting including shadowed direct and indirect diffuse once. Multiply by albedo once. |
| Use the standard material model | `ShadePBR(context, surface)` | Complete linear surface color including indirect light and emission, before exposure and tone mapping. |
| Find the sun for a rim or ramp | `TryGetMainLight(context, light)` | Return the selected eligible directional light. Return false with a zero contribution if absent. Never assume index zero is the sun. |
| Iterate all lights affecting the sample | `GetLightCount(context)` and `GetLight(index, context)` | One list of eligible directionals and local candidates. Indices run from zero up to the count, exclusive. The main light is included once. |
| Use a custom falloff or shadow threshold | `GetLight(index, context)` | A `LightSample` with separate factors and a ready-to-use direct color. |
| Add environment lighting independently | `GetIndirectDiffuse(context)` and `SampleReflection(context, roughness)` | Diffuse illumination and filtered incident reflection. Fall back to ambient and the sky respectively, or black where unavailable. |

Prefer the eligible sun assigned in scene lighting settings. Otherwise select an eligible
directional by stable ID. Looking it up leaves enumeration unchanged. Authors who add the sun
separately skip its ID in their loop. A zero count is valid. An index is local to the context.

Extended shaders use the same calls with clustered or fallback lists. Reserve the selected sun
before truncating the extended fallback list and report the effective limit. Preserve the order
and data of the legacy list for existing programs.

**Light values.** Expose stable `id`, `type`, unit `direction` toward the source, `distance`,
`range`, `sourceColor` (linear tint times intensity), `distanceAttenuation`, `coneAttenuation` and
`shadowVisibility`. Neutral factors are one, including unavailable or disabled shadows. For a
directional light, distance and range are unused. The convenience value `light.color` is
`sourceColor × distanceAttenuation × coneAttenuation × shadowVisibility`. It excludes the surface
normal response, material color and indirect lighting. Reuse the same sample for diffuse and
specular. Custom attenuation works within the light's declared influence bounds.

**Example workflow for two-band shading.** Start from the lit surface template. Read each light
once, choose a band from the dot product of the normal and `light.direction`, and multiply the
band by `light.color`. Sum the results, add indirect diffuse once and tint by albedo. To quantize
shadow edges separately, combine the individual factors with a thresholded `shadowVisibility`
instead of multiplying the ready-made color by a second shadow. The same shader works in a
Standard view and on the Polyx grid.

| Helper group | Planned functions and conventions |
| --- | --- |
| Coordinates and camera | Keep existing transforms. Add `GetViewDirectionWS`, `GetScreenUV`, `LinearEyeDepth` and `ReconstructWorldPosition`. Use a constant direction toward the viewer in orthographic views. Distinguish raster, logical and output pixels. |
| Materials | Provide `UnpackNormal`, `TangentToWorld`, UV transforms, linear color conversion and shared alpha clipping. Use the same coverage logic in color, depth, shadow and selection. |
| Scene and effects | Provide `SampleSceneColor`, `SampleSceneDepth`, `SampleSceneNormal` and `ApplyFog` with declared pass inputs. Scene color reads a completed snapshot. |
| Stylized and Polyx | Provide `SampleLightRamp`, `RimFactor`, `GetLogicalPixel`, `OrderedDither` and `SamplePalette`. Expose the correct grid for the pass so games can share patterns and ramps. |

**Delivery and checks.** Phase 2 ships the context, transforms, material helpers and a custom
two-band example on current lights. Phase 3 adds grid helpers, phase 4 adds clustered lookup,
PBR and environment sampling, and phase 5 connects shadows. Deliver other helpers with their
first consumer. Keep optional includes behind the public entry point and reserve engine paths
in the [include resolver](../Source/ShaderCompiler.cpp). Including the library alone must allocate
no lights, scene copies or Polyx targets. Validate required inputs per pass and report unsupported
stage or resource use at the calling file and line.

Ship searchable signatures, coordinate spaces, defaults and small editable examples in the shader
manual and Code Editor. Start with Unlit and custom lighting, then add PBR, Toon, Polyx, full-screen
and compute templates. Compile these examples with the built-ins. Test zero lights, a point light
with no sun, a masked sun, spot falloff, shadow toggles, 33+ lights, transparent draws, split views
and both projections. Compare a custom diffuse loop with the convenience result and verify that
old shaders still match their baseline. Check the same examples in packed and loose players.

### Shader authoring and migration

1. **Programs and passes.** Extend [ShaderFormat](../Source/ShaderFormat.cpp) with named drawing
   roles for forward, depth, shadow caster, motion, selection, probe capture and custom passes.
   Share deformation and coverage logic. Permit depth-only and multiple color outputs with
   validated formats. Expose depth comparison, write masks, culling, blending and stencil
   operations. Allocate a stencil-capable attachment only when requested.
2. **Resources.** Extend [reflection](../Source/ProgramReflection.cpp) to validate texture
   dimensions, numeric classes and samplers, uniform arrays, structured and storage buffers,
   writable images, push and specialization constants and custom vertex inputs. Validate resource
   counts and alignment against the selected device. Offer scene color snapshots, depth, normals,
   motion vectors, light lists, shadow maps and environment probes through the graph.
3. **Compatibility.** Keep descriptor sets 0, 1 and 2 for view, material and object in the original
   layout. Preserve binding 32 and the 16-texture contract for legacy programs. Introduce a
   versioned extended layout for pass resources. Allow an old shader in a Forward+ scene with its
   documented light limit and a diagnostic. Require displaced surfaces to declare conservative
   bounds. When absent, skip unsafe bounds rejection. If a custom shader lacks a matching
   auxiliary pass, use the conventional draw and report skipped features. Fail validation if
   the missing pass is mandatory.
4. **One schema.** Use reflected types for the Inspector, [C#](../Managed/Lightsteam/Rendering.cs),
   [native setters](../Source/RuntimeMaterials.cpp), Ember and export, including uniforms absent
   from `Properties`. Keep `color` and `albedo` aliases, global versus material precedence,
   private versus shared material semantics and reset on Stop. Define which values persist and
   which are runtime-only. Reject incompatible assignments at the setter with the expected type.
5. **Compilation and variants.** Allow project includes and engine libraries. Resolve relative
   paths, diagnose cycles and track transitive dependencies. Compile keyword combinations used
   by profiles, materials and explicitly registered runtime selections. Report counts and shader
   costs before export. Support a compute dispatch with declared workgroup size, resource uses and
   bounds, and a conventional fallback on devices without the required features.
6. **Caches.** Version [shader packages](../Source/Shader.cpp), the
   [manager format](../Source/ShaderManager.cpp), mesh and material data together where
   interfaces change. Key compiled artifacts by source,
   transitive includes, compiler version, flags, layouts, keywords and pass role. Replace an entire
   shader atomically after successful reload. Preserve the last working version on failure.
   Rebuild stale caches from source and report migration errors without overwriting user assets.

**Resource limits.** Preserve the legacy 16 textures and 64 KiB material block subject to device
limits. For extended passes, publish a budget per target profile for sampled images, samplers,
uniform and storage buffers, storage images, push constants and dispatch dimensions. Use the
lower of the layout and device limits after reserving engine bindings. Check per-stage and
descriptor-set totals. Split uniform data into declared blocks within the supported range and
use structured buffers for large tables. Test 17 images and a table over 64 KiB on capable and
restricted profiles. Reject unsupported layouts at import or export with requested and available
counts, the offending resource and a supported alternative. Never truncate data.

**Runtime passes.** Let scripts select registered keywords, bind typed inputs and outputs on a
camera effect and request a dispatch over a named target extent. Derive group counts from the
reflected thread dimensions. Check limits, partial groups and access modes. Pass-local handles
expire with the pass. Explicit history belongs to the view. Reject stale, missing or conflicting
bindings before recording. Verify an odd-sized compute target across resize and camera removal.

**Shader identity.** At the baseline, [name lookup](../Source/ShaderManager.cpp) picked the first
match and listed built-ins first. Persist project references by UUID and give built-ins stable reserved
IDs. Keep unambiguous `Shader.Find` calls working. Detect duplicate names before upgrading, list
the conflicting assets and offer explicit ID selection. Preserve existing assignments. Register
script-only shaders and keyword selections for export. Test a project shader named `Lightsteam/PBR`
and a shader referenced only by a script in the editor and both player formats.

### Per-renderer material properties

Offer a typed property block on [MeshRenderer](../Managed/Lightsteam/Rendering.cs) with set, get,
clear-one and clear-all operations. Allow colors, vectors, numbers and compatible texture bindings.
Store authored overrides on the component. Keep Play edits transient and restore authored values on
Stop. Applying a tint must leave the shared asset untouched and avoid allocating a private material.

Resolve the view's material first, then apply its compatible renderer overrides. An override wins
over an explicit material value. Preserve [current fallback rules](../Source/Material.cpp) for
listed defaults and globals on unlisted uniforms. Revalidate names and types on reassignment and
reload. Report incompatible entries and keep them inactive. Clearing reveals the underlying value.
Share material coverage across color, shadows, depth, capture and picking. Apply camera-only wall
fading separately from material coverage.

Pack eligible values into instance data. Split batches for incompatible bindings or state and
explain each split in diagnostics. In phase 2 compare two independently tinted objects before and
after clearing overrides. In phase 7 draw 10,000 distinct tints with one shared material, verify
selection and report draws, bytes and material instance counts. Compare shadow silhouettes after
both phases 5 and 7 land.

### Project shader demonstration

Build a water material with opaque scene color and depth, an outline pass,
a compute-written texture and a full-screen palette effect in a game project. Verify they work
without engine source edits. Show the compiled pass list, input requirements and variant counts
beside the HLSL source. Link diagnostics to the originating file, including nested includes.

## Lighting and shadows

### Light units and exposure

Preserve the relative intensity, range and cone response of [existing lights](../Source/ComponentLight.cpp).
For projects opting into physical units, define one world unit as one metre, directional illuminance
in lux and point or spot intensity in candela along the light axis. Apply inverse-square falloff
with a documented near clamp, range fade and cone profile. Keep illumination scene-linear.
Apply camera exposure once before tone mapping. A one-stop increase in exposure compensation
doubles the pre-tone-map signal. Lock exposure for reference captures and strict palettes.

Offer an explicit conversion preview with a shared grey card, reference distance and exposure.
Save converted settings only on acceptance. A legacy brightness value has no unique physical
equivalent. Compare unchanged legacy output, a directional light across distances and point-light
readings at one and two metres outside the clamp and range fade. Verify approximately one quarter
of the intensity at twice the distance with auto exposure disabled.

### Clustered Forward+

Move local lights out of the fixed per-camera uniform array for new shaders. Keep directionals in a
small separate list. Store enabled point and spot lights in a GPU buffer with stable IDs, bounds,
layer masks, range, cone and shadow references. Filter by camera and light layers before assignment.

1. Divide the actual raster extent into screen tiles and depth slices. Start with logarithmic
   perspective slices and linear orthographic slices. Use the padded grid for orthographic Polyx,
   each face projection for splats and the eye projection for forward actors.
2. Test light bounds against clusters and build offset, count and index buffers in compute.
   A depth prepass can prune opaque work. Keep conservative lists for transparent objects, empty
   depth tiles and geometry outside the opaque range.
3. Evaluate each relevant light once per shaded sample and share its attenuation and visibility
   between diffuse and specular terms. Let PBR, Toon and Polyx choose their own response.
   Implement a compatible list lookup for vertex-lit draws or a conservative per-object list.
4. Count overflow explicitly. Grow capacity within a budget and evaluate a complete conservative
   list for overflowing clusters where possible. If a hardware limit forces light selection, make
   it deterministic and report the count. Keep the existing 32-light path for legacy shaders and
   unsupported configurations.

**Check.** Render isolated rooms, many overlapping spots, a bright distant lamp beside a visible
object, transparent glass over empty depth and lights crossing tile boundaries. Compare the
clustered result against a reference that loops over all enabled lights at 1, 32, 33 and several
hundred lights. Force overflow and a compute-disabled fallback. Record missing contributions,
cluster occupancy, build cost and shading cost.

### Real-time shadows

- Add per-light enable, strength, distance, bias, normal bias, filter and resolution controls.
  Add caster and receiver controls to renderers, including independent layer masks.
- Start with a directional light. Fit cascaded shadow maps to camera coverage, stabilize the light
  projection on its texel grid and blend cascade boundaries. Offer crisp comparisons and filtered
  percentage-closer sampling. Verify acne, detached contact shadows and camera-motion shimmer.
- Add spot projections and six-face point shadows. Allocate tiles or layers from a bounded pool.
  Prioritize by contribution, reuse valid static results and invalidate for moving lights, casters,
  material coverage, pose or changed bounds. Show allocation, update cost and unshadowed fallbacks.
- Cull from the light so offscreen objects can cast into view. Share maps only across matching
  caster poses, masks and coverage. Evaluate Polyx snap groups consistently across passes. For
  splats, ensure shadow coverage includes captured surfaces outside the eye frustum. Invalidate
  cached lighting when shadow visibility changes.

**Check.** A wall blocks a point light, a spot respects its cone and a walking rig casts a matching
silhouette. Test cutout leaves, negative scale, camera zoom across cascade splits, moving doors,
a static background and an exhausted pool. Verify shadow visibility separately from stylized ramps.

### Environment, reflections and global illumination

Separate visible sky, environment illumination and reflection intensity. Import HDR panoramas and
cube faces. Bake diffuse irradiance, roughness-filtered specular mips and a reflectance lookup for
image-based lighting (IBL). Support local reflection probes with bounds, priority, blending and box
projection. Offer baked and budgeted refresh modes. Avoid recursive capture by sampling completed
probe generations. Keep reflection probes separate from Polyx sampling probes.

Ship IBL and local reflections in phase 4 without a scene bake. In phase 9 add static contributor
flags, lightmap UV validation or generation, chart padding, atlas allocation and a bake that records surface,
light and environment dependencies. Store linear irradiance and sample interpolated light probes
for moving actors. Define direct, baked and mixed contributions to prevent double counting.
Show stale bakes, invalid UVs and probe gaps. Package baked data with the scene and allow a simple
ambient fallback. Evaluate fully dynamic indirect lighting separately after profiling.

**Check.** Rotate the sky over a roughness chart. Move a metal object between indoor and outdoor
probes, then a diffuse animated character through a baked room. Confirm indirect color bounce,
continuous transitions, no duplicate direct lighting and valid output after export.

## Image quality and post-processing

### Color, depth and composition

Use linear lighting and blending throughout. Decode sRGB color exactly once. Keep normal maps,
masks, IDs and depth in their intended numeric spaces. A high dynamic range (HDR) profile uses a
floating-point scene target such as RGBA16F when available. Preserve highlights and bright emission
until exposure and tone mapping. Keep ordinary RGBA8 output for existing displays, captures and
materials. An HDR scene buffer alone does not provide HDR monitor output.

Make sampleable depth, normals, object IDs, material parameters, velocity and stencil optional.
Only emit the subset a pass needs. Document units, coordinate direction, clear values, encoding
and validity for each named input. Linearize depth using the actual projection. Resolve multisample
attributes consistently with the chosen visible surface. Never average object IDs or blend depth
across foreground edges. Keep intermediate buffers linear through stack composition, then encode
once for the destination. Check both player blits and the editor's textured Game panel.

### Ordered effects

Provide a reusable effect stack asset with enable switches, parameters, a preview toggle, ordering
within each stage and custom full-screen materials. The graph validates the dependencies. Each
compatible world camera group receives one post chain. A new overlay cannot regrade previously
composited views. Separate incompatible groups before composition. Screen UI bypasses world effects
by default.

| Stage | Planned operations and inputs | Acceptance case |
| --- | --- | --- |
| Before opaque lighting | Optional depth/normal prepass, screen-space ambient occlusion (SSAO) and decals for participating surfaces | Contact darkening affects ambient light. Decals respect surface and layer masks. |
| Opaque scene | Sky, direct and indirect lighting, optional screen-space reflections (SSR) with reflection probe fallback | A reflected object leaving the screen fades to a valid probe. No feedback from the image being written. |
| Atmosphere and transparency | Depth fog, volumetric light and light shafts, color copy for refraction, soft particles, sorted blended surfaces | Glass, smoke and water intersect the opaque world correctly. Verify fog order around transparent layers. |
| Temporal and lens effects | Motion vectors, temporal anti-aliasing (TAA) or reconstruction, depth of field and motion blur | Camera cuts, disocclusion and moving limbs leave no persistent trails. Disable unavailable inputs explicitly. |
| HDR finish | Manual or histogram-based automatic exposure, thresholded bloom, tone mapping and color grading with a lookup table | Hold bright emission detail, adapt across a doorway and avoid double tone mapping in a camera stack. |
| Display and style | Optional fast approximate AA (FXAA), vignette, film grain, palette, dithering, CRT and custom effects | Each effect can be bypassed. Pixel-grid effects use logical coordinates before upscale. Monitor-space effects are explicitly placed afterward. |

For a stylized camera, let artists lock exposure and apply color correction before final palette
selection. A strict palette mode prevents later operations from introducing new world colors.
With Polyx splatting, keep the patch grid stable in probe space and shade from the display
camera. Screen effects can move relative to those texels. Show this behavior in preview.

### Anti-aliasing and temporal history

- **None** is the default for crisp Polyx views. Keep jitter, linear upscaling and
  temporal filtering off their logical grid by default.
- **FXAA** provides a low-cost display-space option. **MSAA** uses supported color and depth
  sample counts for geometry edges. Resolve before single-sample consumers and define a separate
  path for effects that require resolved normals, depth or IDs.
- **TAA** uses a jittered draw projection, unjittered input mapping, previous view and object
  transforms and previous skinned positions. Reject history on coverage or depth disagreement.
  Clamp neighborhood color, limit contribution on reactive transparency and reset history for
  cuts, changes of size, projection or technique, and invalid prior frames.
- Make the primary method a single profile choice. Later temporal upscaling can reuse motion and
  history with separate render and output sizes. Keep any dynamic resolution policy independent of
  an artist's fixed Polyx grid.

## Scene scalability

Use [RenderTrace](../Source/RenderTrace.h) to distinguish CPU scene traversal and submission,
shader cost, shadow work, post, texture traffic and waits before choosing optimizations.

| Work | Design | Verification |
| --- | --- | --- |
| Visibility | Maintain spatial bounds for static and dynamic renderers. Query layers, frustum and projected size per view. Batch opaque work by pass, pipeline, material and geometry with depth buckets. | Compare visible IDs with a conservative brute-force reference. Include mirrored transforms and edge-of-grid actors. |
| Instancing | Combine compatible meshes and materials with per-instance transform, normal basis, object ID and property data. Partition opposite winding. Use indirect submission where supported. | Repeat one mesh 10,000 times and compare draws, CPU time and pixels. Verify culling, picking, unique overrides and shadow parity when shadows are available. |
| Mesh level of detail (LOD) | Select by projected size with hysteresis and optional dithered transitions. Allow authored shadow and probe LOD. Use logical pixels for Polyx. | Slow zooms avoid repeated switching. Observe silhouette stability in the main view, shadows and all probe faces. |
| Occlusion | Build a conservative hierarchical depth pyramid when beneficial. Start with bounds tests and keep uncertain or newly revealed objects visible. Reset stale visibility after a cut. | A corridor hides work while a rapid doorway turn reveals all geometry. Compare against occlusion disabled. |
| Transparency | Keep opaque, masked, blended and additive queues distinct. Add sorting layers and explicit priority. Sort blended objects back to front within a layer and include applicable emitters. Evaluate weighted order-independent transparency for intersecting surfaces. | Check overlapping glass, smoke, crossing geometry and dithered walls. Document approximation limits and added memory. |
| Streaming and animation | Budget texture uploads, share matching visual poses and cull each view conservatively. Add optional instanced particle billboards and soft depth fades. | Stream a scene during a camera cut. Track upload spikes, motion coherence, shadow-only casters and missing frames. |
| Pipeline preparation | Build common Vulkan state variants before first use. Persist a compatible driver pipeline cache and retain the independent shader artifact cache. Keep a safe rebuild path. | Compare cold, warm and invalid-cache starts. Measure first-use stalls after changing blends, sample count or a shader. |

**Transparency limits.** Whole-object sorting cannot order every fragment of intersecting glass.
Treat weighted blending as an optional approximation for suitable smoke and overlapping surfaces.
Keep ordered refraction and destination-dependent blends separate. Compare crossing panes, smoke
and water against a reference from several angles. Document remaining errors and enable the extra
buffers only where the measured improvement justifies them.

If recording remains a measured CPU bottleneck, separate preparation of immutable draw lists from
submission. Introduce worker command pools per flight only after resource ownership and timing
justify them. Keep editor operations off rendering workers.

## Native Polyx

Enable Polyx on the existing Camera component. A view controls grid and probe sampling. Use the
common geometry, light and surface inputs for the appearance. The Scene camera stays independent,
with an explicit preview of the selected camera. All persistent state belongs to the individual
view, including isolated previews.

### Camera and object controls

- **Polyx mode** controls grid sampling and texel splatting. Materials own
  light ramps. Both modes can share grading, ink, palettes and dithering. Allow camera-local
  overrides for framing and resolution. A profile change should be undoable and show which
  cameras share the asset.
- **Orthographic** exposes visible rows, adaptive columns or locked framing, integer fit or fill,
  stepped or smooth pan, pixel zoom and a snap policy during rotation. Start with 270 rows,
  adaptive columns and smooth pan. Keep ordinary orthographic size available for optical zoom.
- **Pixel Snapping** defaults to on per camera. Disabling it bypasses object and group
  snapping in both projections and lens snapping in orthographic views. Preserve Smooth Pan,
  Snap During Turns, animation pose rate, grid resolution and the texel splatting setting.
- **Texel Splatting** defaults to on for both projections. Keep the saved per-camera toggle,
  face resolution and grid spacing in world units. Show probe status alongside grid diagnostics.
  Keep the experimental label until the moving-camera tests pass.
- **Mesh Renderer** chooses the inherited surface, a Polyx material override or conventional
  drawing. A render-only snap group can designate a shared pivot for a moving hierarchy. Optional
  yaw steps can use 45 degrees. Offer an isometric camera preset. Gameplay camera components
  or scripts own focus, follow, orbit and free pan. The renderer consumes the resulting pose.

**Example workflow.** Set an orthographic gameplay camera to Polyx, choose 270 rows and enable
smooth pan. Mark the player's root as the snap pivot for its body and equipment. Give the player an
ink outline and let the floor inherit the scene palette. Open a second, standard perspective view of
the same player in an inventory Render Texture. The portrait uses the original material and
continuous pose. Its camera never inherits the gameplay camera's rounding. Changing projection
preserves the camera's splatting toggle.

### What becomes native

| Requirement from the thesis or HSP package | Lightsteam implementation | Unity workaround retired |
| --- | --- | --- |
| Render fewer world pixels and keep the HUD sharp | Camera-owned view settings, renderer-owned temporary images, one final composition | Viewport camera, named camera checks and URP renderer feature setup |
| Smooth pixel-perfect panning | Derive a snapped view and a residual crop from the same camera pose | Snap-point object and camera transform changes in late callbacks |
| Moving characters stay aligned | Apply one visual offset to a group of draw matrices for that view | Mirror objects, copied scripts, moved character controllers and execution-order dependencies |
| Camera zoom, orbit and picking agree | One projection and output mapping shared by rendering and input | Additional rig transforms and replacement ray and screen-coordinate wrappers |
| Control cel lighting, outlines and faded occluders | Shared surface functions, scene depth, normals and per-object style data | Unlit shader workaround and manual buffer-copy features |
| Preview during editing and support multiple views | Runtime camera path with separate editor and simulation state | Global active rig, setup wizard and serialized private target overrides |
| Stepped character motion | Preserve stepped keys through import and playback. Offer pose sampling at a chosen cadence independently of movement and physics | Import script that rewrites every animation curve |

The supplied **HSP 3D Pixel Camera 1.1** implements the camera side. The wider art direction comes
from Robert Recordà i Illas, *Developing 3D Pixel Art Rendering*, sections 5.1–5.2 and 5.5,
especially figures 30, 32, 39 and 42. The package references are `HSPCameraManager.cs`,
`HSPSnapper.cs`, `HicSuntPixelPass.cs` and the HSP 6.6 documentation. Implement the behavior in
engine-owned code. No Unity runtime, package assets or vendor edits are required.

### Orthographic Polyx

#### Derive the camera without moving it

Choose the visible logical height `H` and width `W` before deriving the draw projection. Use the
fitted destination in physical pixels after DPI and viewport conversion. Skip empty rectangles.

| Framing | Rule before pixel zoom | Resize behavior |
| --- | --- | --- |
| Adaptive columns, integer fit | Choose `k = floor(height / H)`, limited to at most the destination width. For `k ≥ 1` use `W = floor(width / k)` and a projection aspect of `W / H`. | Keep vertical coverage and integer scale as the width changes. Center the grid and put any odd extra pixel on the right or bottom. |
| Locked framing, integer fit | Keep the authored `W × H`. Use `k = floor(min(width / W, height / H))`. | Preserve world coverage and accept larger bars when the integer scale drops. |
| Fill | Derive `W = round(H × contentAspect)` with at least one column. Scale uniformly to cover the rectangle and crop the excess centrally. | Expose the fractional scale and uneven pixel widths. |

If integer fit gives zero, keep the logical target, derive adaptive width from the aspect when
needed and use uniform nearest downsampling to fit in both the player and preview. Flag lost
detail. Never divide by zero or silently switch projection. Use the final content rectangle and
crop for input. Verify 1919 × 1080 ↔ 1920 × 1080 at 270 rows. Adaptive mode keeps 4× and changes
479 columns to 480. Locked 480 × 270 intentionally switches from 3× to 4×. Repeat below 270
output rows, at odd sizes and with pixel zoom.

Use `p = 2 × orthographicSize / H` world units per texel, a fixed world anchor `A` and camera
right, up and forward vectors `R`, `U` and `F`. For position `C`, compute in double precision where practical.

```text
q = (dot(C - A, R), dot(C - A, U), dot(C - A, F)) / p
n = roundNearestEven(q)
r = q - n
drawCamera = C - p × (r.x × R + r.y × U + r.z × F)
```

Round all three orthographic axes and use only the two projected residuals for smooth pan. Preserve the simulation pose.
Anchor each calculation to the world so reversing direction or replaying a frame cannot accumulate
drift.

For smooth pan, add one guard texel per edge. For filters that need neighboring pixels, add the
combined sampling radius of the enabled effects to that guard. With total guard width `g` per
edge, expand the draw frustum and culling to `(W + 2g, H + 2g) × p`. This preserves the visible
world size when toggling smoothing or outlines. For an unzoomed image the crop starts at
`(g,g) + r` in source texels with positive Y up. For a zoomed crop of size `Z`, start at
`(paddedSize - Z) / 2 + r`. Convert Y once for Lightsteam's top-left output convention. In stepped
mode use a centered crop without the residual.

For pixel zoom, use an integer crop in strict mode and recompute display scale from the cropped
extent. Align the centered crop to a texel boundary, assigning any extra texel consistently to
one edge. Sample at output pixel centers with nearest filtering and clamp.

At positive integer scale `k`, replace `r` in the smooth crop with `(roundNearestEven(k × q) - k × n) / k`.
Rounding the combined displacement first keeps the step consistent across zero and grid boundaries.
At 1×, the smallest crisp step is one logical pixel.

**Reference case.** A 1920 × 1080 view at 270 rows has 480 × 270 visible texels, a 482 × 272 padded
target with pan alone and a 4× display scale. A quarter-texel camera pan shifts the scene by one
output pixel in smooth mode. Stepped mode holds until the grid changes. A full texel shifts both by four
pixels. Repeat with a two-texel outline radius and a 486 × 276 target. Ink must remain continuous
at every viewport edge without an empty border.

#### Objects, animation and rotation

Compute a group's delta from its world pivot using the same basis and grid. Apply that delta once to
the group's draw matrices, including attachments and all parts of a skinned character. Preserve
relative bone transforms. Group connected scenery by its common pivot to preserve relative offsets. Recompute inverse
matrices and transform or conservatively expand bounds for culling. Use the same visual pose in
depth, outline, picking and color passes.

**Held poses.** [glTF import](../Source/GltfImport.cpp) recognizes stepped keys and
[Animation](../Source/Animation.cpp) evaluates them. Preserve each STEP channel through
[render interpolation](../Source/ComponentAnimator.cpp). A 0° to 90° key change must never
produce a 45° intermediate from tick interpolation. For smooth source clips, optionally hold
the visual bones at a selected rate while root movement follows the current simulation. Apply
the [visual pose rules](#visual-pose-ownership) before group snapping.

**Turn policy.** Fixed-angle turns snap at each selected angle. During continuous rotation the
camera pauses its own snapping by default. Keep object groups snapped to the rotating axes.
Use `SnapDuringTurns` to keep the camera snapped too. Detect motion from the final camera orientation, including Timeline and
scripted animation. Use separate start and stop thresholds and a short settling interval to
avoid repeated toggles. Recompute from the world anchor on settling or a cut. Expose the active
state and residual shimmer in preview.

**Check.** At 60 displayed frames per second, hold a 12 Hz pose for five frames while the portrait
shows the same smooth clip at full rate. Verify the weapon, bounds and silhouette in both views.
Repeat with STEP keys, an event crossing and a scripted orbit. Open and close the Scene preview,
Timeline and portrait in different orders. Compare event counts, root motion, collisions, sample
times and final grid alignment against the same replay without previews.

### Polyx with texel splatting

Both projections use [Dylan Ebert's texel splatting method](https://dylanebert.com/texel-splatting/).
A probe captures six square perspective views around a point in the world. Each
captured surface sample, or texel, becomes a small patch in 3D. Turning the camera changes how we
see those patches while the sampling grid stays fixed. Newly revealed geometry, transitions between
grid cells, moving meshes and view-dependent highlights need explicit handling.

Orthographic cameras capture eligible meshes after grid snapping, including explicit snap groups.
A correction along the viewing axis must reach the probe and the camera together for depth checks
to agree. Reproject onto the padded logical grid, then apply the existing Smooth Pan crop and
point sampling. Perspective cameras keep the probe in world space because their pivot corrections
vary with the eye. Use the full output for perspective splatting and the logical grid when disabled.

#### Experiment and promotion criteria

Start with one fixed grid probe and compare static rotation, pan and a doorway traversal against
ordinary low-resolution perspective rasterization. Match field of view, output extent, content,
lighting and the camera path. Record coverage and stability before adding any fallback. If holes
require a second view, try a single camera-aligned raster of the same static surfaces first.
Compare its cost, shimmer and coverage with a six-face eye probe refreshed every frame. Keep the
cheapest option that meets the [quality and timing budgets](#performance-and-reliability).
Add a previous grid capture only if crossing cells still fails the transition test. Each added
capture needs a measured benefit. Disable the experiment independently per view.

#### Proposed Lightsteam implementation

1. **Capture opaque surfaces.** Start with static, opaque Polyx geometry. Round the camera position
   to the nearest point of a fixed world grid using the profile's cell spacing. Keep the origin
   unchanged within the cell. Capture six world-aligned 90-degree faces at that point. Store face
   depth, packed normal, surface parameters and stable object/style ID. Reserve an invalid ID for
   empty texels. Reconstruct position from depth to save bandwidth. Cull each face independently
   of the display camera.
2. **Shade through the eye camera.** Draw participating meshes with their own forward programs.
   Sample the resulting color at each projected texel center after depth validation. Use the
   current eye for lighting, derivatives, time and coverage. Refresh the probe for arbitrary
   custom vertex motion and cutouts. Accept both surface and explicit vertex/fragment shaders.
3. **Project to the real camera.** Decode hardware depth to positive face-axis depth `d`.
   For face ray `v`, use `origin + v × d / max(abs(v.x), abs(v.y), abs(v.z))`. Generate four corners at
   half-texel offsets using that same face depth. Draw instanced quads and limit edge expansion
   using neighbor depths and grazing angle. Test cracks and overlap independently.
4. **Fill newly visible surfaces.** When using an eye fallback, compare valid coverage, object
   ID and positive linear depth in the real camera. Prefer the grid for matching surfaces within
   a tolerance based on depth precision and the projected texel footprint, capped to protect thin
   blockers. Outside tolerance choose the nearer valid surface even for equal IDs. Break ties
   between different IDs deterministically. Record holes before and after repair, fallback
   coverage and false occlusion on rails and doorframes.
5. **Cross grid boundaries.** Keep the current cell until the eye crosses a hysteresis margin.
   Reuse a pending capture on reversal and publish only complete generations. With a previous
   capture, choose between matching visible samples using a 4 × 4 ordered pattern anchored to
   stable surface coordinates. Keep the nearer valid surface at disocclusions. Retire the old
   generation after transition. Invalidate affected geometry or shading on scene, material,
   light or layer changes. Reset on teleports, scene loads or incompatible edits. Oscillating
   between 0.499 and 0.501 cell lengths must avoid a new capture every frame.
6. **Finish in camera space.** Write resolved color and projected depth. Draw conventional opaque
   actors, moving props and other excluded geometry against that depth. Sort blended emitters
   with glass and other translucent surfaces. Keep additive particles in their own queue.
   Each object has one owner for its visible surface. Moving subjects can still shimmer in this
   first version. Measure that separately before extending capture to dynamic geometry.

A probe stores just the nearest layer along a direction. Large grid cells reveal more missing
surfaces. Small cells cross boundaries more often. Expose both problems in a repeatable camera path
before choosing presets. Keep this data local to Polyx. A full-screen deferred renderer for every
game is unnecessary.

**Dynamic geometry experiment.** Reuse the view's visual pose and skinned vertices for a separate,
refreshed dynamic capture. Composite dynamic and cached static samples by face depth before shading.
Clearing the dynamic layer must reveal the original static sample immediately. Compare this against
forward actors using a running character crossing a door, a moving platform and an opening gate.
Keep blended glass and particles in the sorted forward stage.

### Shading shared by both techniques

Use the [game shader library](#game-shader-library). Standard materials retain their own shaders.
Polyx can use a simple constant-color surface or a mapped surface with albedo, normal, smoothness
and emission. Adapt existing Lit fields and preserve Unlit colors by default. Supply tangents
through the mesh, import and skinning paths for authored normal maps. Give unsupported custom
materials a documented conventional draw path until they provide a capture variant.

| Artist control | Orthographic evaluation | Perspective evaluation |
| --- | --- | --- |
| Optional bands and palette | Use the material shader on the grid, then apply any selected camera palette | Sample the material at each visible patch center and apply the camera palette after repair |
| Silhouette and crease lines | Compare depth, object IDs and normals before upscale | Compare adjacent probe samples across face boundaries. Resolve contact edges with forward actors separately |
| Per-object ink | Select a width in logical pixels and style by ID. Allow white daylight ink, black night ink or no ink | Select the same style by ID with width in probe texels. Projected width can vary |
| Fading a blocking wall | Use the same ordered cutout in coverage, depth and color so the character shows through | A single cached layer has no hidden character data. Draw participating blockers in the dynamic path and exclude them from static captures |
| Highlights, rim and atmosphere | Shade against the orthographic view direction. Apply optional grade before the HUD | Keep view-dependent terms out of cached diffuse lighting. Apply after reprojection with an explicit stability tradeoff |

**Fading walls and ink.** Select reveal targets and eligible occluders per view by layer and
renderer flags. Project the protected part of the target and its depth. Fade only participating
surfaces between the eye and that target inside the reveal area. Use one ordered threshold per
logical pixel for all blockers on the ray, anchored to the snapped grid before the pan crop.
For perspective forward blockers use the resolved camera grid. Keep the phase stable across
frames. Classify real edges and their owning style from intact coverage before discarding samples.
Apply the same cutout to visible depth, color, ink coverage and visual picking. Holes must never
generate a ring of ink. Keep this camera effect independent of physical collisions and sun shadows.

Test two walls in front of one moving character with a third wall behind. The shared holes must
reveal the character, preserve the rear wall and leave the portrait unaffected. Compare the
thesis's unoutlined character with an ink-enabled variant while panning and changing the palette.

Share the same surface library across terrain, vegetation and water. Add animated cloud shadows
using a directional light cookie and optional light shafts through the atmosphere pass. In the
prototype, use fully lit visibility until shadow maps are ready. Connect the shared clustered
lighting and shadow passes in phases 4 and 5. Keep palette selection independent of the light
list source.

**Texel probe resource budget.** At 16 bytes per texel, one six-face 256² probe uses 6 MiB.
The optional current, previous and eye probes together use 18 MiB per perspective view at 256²
or 40.5 MiB at 384². This estimate excludes shaded output, resolve targets, additional in-flight
versions and allocation overhead.
Measure allocated memory and capture work before choosing presets. Standard cameras and Polyx
cameras with splatting disabled should request no texel-splatting images. Reflection probes have a separate budget.

## Input, UI and preview contract

Use the **same view description** for drawing and coordinate conversion. Convert window or fitted
Game panel coordinates to output pixels, subtract the content rectangle origin, invert the exact
crop and scale, then unproject through the draw lens. Reverse those steps for world-to-screen.
Exclude bars from hit tests. Keep `Camera.PixelRect` in output coordinates. Expose the fitted
content rectangle, logical extent and actual raster extent separately. The perspective ray uses
the actual eye. Verify projected points round-trip within one output pixel for both framing
modes, fill, pan, zoom and split-screen views. Test hits just inside and outside each bar.

Update both paths in [PlayerAPI.cpp](../Source/PlayerAPI.cpp), including the fast project call, plus
[managed camera conversions](../Managed/Lightsteam/Camera.cs), [world UI hit
testing](../Source/ModuleUI.cpp) and [gizmo rays](../Source/Gizmos/GizmosInteraction.cpp). Account
for the [Game panel](../Source/WindowGame.cpp) fitting a chosen output into a different window size.
Offer a 1:1 inspection view to distinguish panel resampling from the game output.

An ordinary physics ray tests real colliders. A snapped visual pivot or enlarged splat can differ
from that hit. For exact visual selection, return the winning ID and depth from the rendered view on
demand, with an asynchronous readback tied to its frame. Keep physics queries independent. A debug
overlay should show logical grid, crop, snap groups, depth, probe ownership, transition state and
fallback reasons.

## Release checks

### Required scenes and comparisons

| Scene | Compare | What to record |
| --- | --- | --- |
| Standard regression | Old projects, a custom shader, a cyclic feed, a minimap and split screens with the new profiles disabled | Output and visible IDs against the baseline. Explain every intended image change. Check no Polyx allocations or probe draws. |
| Material laboratory | Shared textures, metal and dielectric spheres, normal maps, vertex colors, UV1, negative scale, a cutout and a skinned character | Import and reimport fidelity, charts, material values, cold versus warm load and editor versus exported samples. |
| Game shader library | Legacy Lit, a custom two-band surface, a hand-written diffuse loop, an Unlit template and a missing optional input | Compare light contributions and legacy output. Check diagnostics, include-only reload, script-only export and unused resource counts. |
| Light stress | Separated rooms, dense lights, glass, offscreen casters, moving sun and an exhausted shadow pool | Compare all-light, clustered and fallback outputs. Report accepted, culled and overflowing lights, shadow coverage and pass timings. |
| Dense outdoor scene | 10,000 repeated props, animated crowds, foliage, particles and streamed terrain | Draw calls, instance and triangle counts, memory, uploads, visible IDs and frame time with each optimization toggled. |
| Camera and post stack | HDR interiors and exteriors, glass, moving highlights, text, multiple cameras and cut transitions | Exposure, AA edges, motion trails, transparent depth, correct color conversion and HUD sharpness. |
| Orthographic Polyx | Tiled floor, 12 Hz rig and weapon, door, ink changes, two blocking walls and a live 60 Hz portrait | Verify snapped splats, the 4× pan example, negative half-steps, thesis figures 39 and 42, picking within one output pixel, intact wall edges and unchanged gameplay replay. |
| Perspective Polyx | Static rotation, doorway traversal, thin rails, moving gate and actor, rapid grid reversals and teleports | Compare a plain low-resolution perspective camera on the same path. Record texel identity, uncovered pixels, eye fallback fraction, seam errors, actor shimmer and peak probe memory. |

Record deterministic camera paths and fixed frame inputs. For static scenes compare aligned pixels
and object IDs. For motion compare the same surface after reprojection and exclude intentional
disocclusions from the stability score. Report disocclusion separately. Match gameplay transforms,
collisions and animation events with Polyx enabled and disabled.

### Performance and reliability

Capture the baseline before changing behavior. Fix the hardware, driver, build, viewport, content
and camera path for each comparison. Record median, 95th and 99th percentile CPU and GPU frame
times, individual pass times, shader compilation, peak GPU allocation and upload traffic. Compare
cold starts, warmed runs and several camera counts. No performance results are claimed here.

At the end of phase 0, record numeric limits per hardware tier, resolution, camera count and
profile. Use the baseline to set allowable regression and the target frame rate to set the
frame-time budget. Freeze limits before comparing candidates. For new techniques record thresholds
against their reference scene before choosing a default. Missing measurements keep a feature
experimental.

| Decision | Required evidence |
| --- | --- |
| Preserve Standard | Image differences within recorded tolerance, identical expected visible IDs, no unexplained legacy changes and zero Polyx allocations or draws. |
| Accept a feature | CPU and GPU p95 and p99 times, peak memory and upload spikes within the recorded caps. No new validation errors, missing required bindings or undeclared fallbacks. |
| Accept orthographic Polyx | Exact integer pan steps, picking within one output pixel, unaffected HUD, identical simulation replay and correct independent pose cadence. |
| Promote perspective Polyx | Improve reprojected static stability over the low-resolution baseline. Meet separate limits for holes after repair, fallback fraction, seam errors, moving-actor shimmer and transition cost, including peak memory with multiple views. |

Run validation separately with the Vulkan debug and synchronization checks enabled. Exercise
resize, minimize and restore, forced loss of optional features, missing assets, stale cache data,
rapid grid reversals, camera cuts and resource retirement with both frames in flight.
Inspect invalid graphs and pass hazards in the editor. Provide a clear diagnostic for every
unsupported configuration and explain how to recover. Preserve the
last valid state where recovery is possible.

### Integration for every milestone

1. Persist versioned profiles through the resource system and reference them in project settings,
   cameras, scenes and prefabs. Round-trip undo, redo, save, reopen, Play and Stop. Validate invalid
   references without overwriting authored values.
2. Provide Inspector controls and typed [C# camera settings](../Managed/Lightsteam/Camera.cs). Use
   the same validation for runtime changes and Ember actions. Expose the effective technique,
   content rectangle and fallback reason. Keep the original camera APIs usable without an HSP
   wrapper.
3. Use the same scheduling for the player, Game view, Render Textures, Scene camera preview,
   Timeline and [isolated simulation captures](../Source/EmberCapture.cpp). Compare live Game
   captures with the visible panel. Verify isolated rendering cannot alter live histories,
   targets, animation detail or camera state.
4. Include profiles, overrides, ramps, textures on reflected bindings even when absent from
   `Properties`, and all reachable or registered shader variants in [game export](../Source/GameBuilder.cpp).
   Package specialized GPU kernels with the runtime. Invalidate
   affected shader caches when the shared HLSL library or resource layout changes. Test loose and
   packed games without editor assets or a shader compiler. Extend the export
   manifest and player checks beyond uniform sizes and image counts to cover selected formats,
   stage capabilities, storage limits and all required runtime variants.
5. Extend [Vulkan tests](../Source/VulkanTest.cpp), [script tests](../Source/ScriptTest.cpp) and the
   existing [editor test suites](Testing.md). Exercise 1×, 3×, 4× and 6× scales, negative
   half-steps, odd sizes, 125% and 150% DPI, partial viewports and texture feedback. Run
   synchronization validation separately from timing. Record warmed frame time distributions and
   memory by technique on the same hardware.

### Completion criteria

A milestone is ready when its scene can be authored, saved, reopened, played and exported using
the same settings. Include image comparisons, timing data and known limitations with each review.
Keep the reference player runnable without editor services. Update the developer manual, shader
and C# references, sample projects and Ember's searchable documentation alongside each delivered
feature.

Ship a conventional 3D profile and stable orthographic Polyx independently of the perspective
experiment. Promote perspective Polyx only after it passes the quality and cost checks on target
hardware. Fully dynamic indirect lighting and any future deferred path remain separate decisions
that require their own evidence.
