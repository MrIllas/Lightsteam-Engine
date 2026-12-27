# Lightsteam rendering and shading plan

**Proposal · No implementation yet**

Reviewed against `Skeletal-Animations` at `04679e6`, including the working tree. This plan
supersedes the standalone Polyx proposal. [Rendering internals](Vulkan.md) describes the current
implementation. All new settings, formats, pass names and milestones below are proposed.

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

**First demonstration.** Display the same animated character in a conventional 3D inventory view
and a smooth, orthographic Polyx world. Keep the HUD sharp, preserve the character's true pose and make
a click agree with the displayed camera. This tests view isolation before the more expensive
lighting, post-processing and perspective work.

[Roadmap](#delivery-roadmap) · [Profiles](#profiles-and-art-direction) ·
[Frame graph](#frame-architecture) · [Assets](#textures-meshes-and-import) ·
[Shaders](#shaders-and-materials) · [Lighting](#lighting-and-shadows) ·
[Post-processing](#image-quality-and-post-processing) · [Scale](#scene-scalability) ·
[Native Polyx](#native-polyx) · [Orthographic](#orthographic-polyx) ·
[Texel splatting](#perspective-polyx-with-texel-splatting) · [Verification](#release-checks)

## Delivery roadmap

The numbers identify deliverables. The dependency column shows which work can proceed in parallel.
Each row includes editor controls, persistence, runtime behavior and a demonstration. An early
prototype can use the existing lights and materials. The final demonstration uses the shared
systems listed below.

| ID | Deliverable | Needs | Evidence to advance |
| --- | --- | --- | --- |
| 0 | Baseline and correctness | Current checkout | Record repeatable frames, captures and timings. Reproduce the material, winding, color and alpha risks below. Add regression cases for confirmed defects. |
| 1 | Profiles, view mapping, render graph and Vulkan targets | 0 | Run the standard path through screen, feed, preview and player. Verify sampled depth, HDR round-trip, mixed viewports and zero Polyx allocations when disabled. |
| 2 | Texture, vertex, import and skinning contracts | 0 | Import a material test set and a rig. Check mip filtering, compressed residency, tangent frames and reimport without losing edits. |
| 3 | Programmable passes, material schema and built-in shaders | 1, 2 | Draw the same asset with Lit, Unlit, PBR, Toon, Flat, VertexLit, MatCap and a custom shader. Hot reload and export all variants. |
| 4 | Native orthographic Polyx | 1 for camera, 3 for surfaces | Demonstrate a stable pan, snapped rig, ink rules, dithered wall, accurate input and sharp HUD beside a standard camera. |
| 5 | Clustered Forward+ | 1, 3 | Compare many lights against an all-light reference. Include transparent fragments, an orthographic grid, overflow and the compatibility path. |
| 6 | Dynamic shadows | 1, 3 | Test directional cascades, point and spot maps, cutouts, moving casters and Polyx stability. Connect the same visibility result to both light paths. |
| 7 | Environment lighting and baked indirect light | 2, 3, 6 | Demonstrate sky lighting, local reflections, static bounce light and a moving character crossing probe volumes. |
| 8 | Core post stack and anti-aliasing | 1, 3 | Show exposure, bloom, tone mapping, grading, FXAA and MSAA. Compare editor and player output with untouched UI and a crisp pixel-art profile. |
| 9 | Large scenes and streaming | 1, 2, 3 | Demonstrate instancing, mesh LOD, occlusion, texture residency and pipeline warm-up. Measure the same dense scene with each feature toggled. |
| 10 | Perspective Polyx | 1, 3 and instanced draws from 9 | Demonstrate probe capture, splatting, transitions and foreground depth. Repeat with 5 and 6 enabled. Measure newly revealed surfaces and animated subjects separately. |
| 11 | Advanced materials, temporal effects and atmospheric effects | 5, 6, 7, 8 | Show temporal AA, motion vectors, ambient occlusion, reflections, depth effects, volumetrics and advanced surfaces with documented fallbacks. |
| 12 | Extension tools and release verification | 3, 8 for authoring, all applicable rows for release | Create custom compute, full-screen and geometry effects in a game project. Verify exported builds, migration, mixed cameras, GPU limits and performance reports. |

**Parallel delivery.** Start 1 and 2 after the baseline. Prototype the camera part of 4 during
asset work. After 3, lighting, post-processing, draw batching and Polyx shading can progress
independently. Prototype a single static perspective probe as soon as the attachment and
instanced draw paths exist. Keep that experiment independent of shipping orthographic Polyx.
A future visual Shader Graph uses the same compiler and material schema. Its editor can ship
separately from the runtime and text shader tools.

## Starting point and compatibility

| Current evidence | Change to protect existing games |
| --- | --- |
| [Graphics](../Source/Graphics.cpp) uses Vulkan 1.3, dynamic rendering, VMA, two frames in flight, one RGBA8 color target and discarded D32 depth. | Preserve device selection and the simple path. Negotiate new formats, compute and sampling features per profile. |
| [Renderer](../Source/Renderer.cpp) selects up to 32 lights per camera, prioritizing directionals then camera distance. [Lit](../Source/BaseShaders.h) loops separately for diffuse and Blinn–Phong specular. | Preserve Lit values and old shader bindings. Add clustered variants and explicit PBR conversion. |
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
- Edit only an included shader file. Compare clean and cached results and restore the last valid
  complete program on compilation failure.

## Profiles and art direction

Resolve the project default, then the camera override, then the device quality budget. The project
may supply an ordered effect stack and a default material for new assets. Changing a profile leaves
existing material assignments intact. A material can opt into a view-specific surface override.
Quality tiers control cost such as shadow resolution, distance, sample count, texture residency
and probe updates. Keep palette choices, ink rules and logical pixel size under artist control.

| Editable starting profile | Surface and lighting | Presentation |
| --- | --- | --- |
| Standard 3D | Existing Lit, Unlit and custom materials | Original full-resolution output by default |
| Realistic | PBR, clustered lights, filtered shadows, sky and local reflections | Linear HDR, temporal AA, exposure, bloom and grading |
| Anime | Toon ramps, hard shadows, rim highlights and selective ink | Edge detection, optional MSAA and grading |
| Low-poly or painted | Flat, VertexLit, MatCap or Unlit | Optional fog, restrained lighting and optional FXAA |
| Retro 3D | Vertex lighting, nearest sampling and optional geometry quantization | Low resolution, palette reduction, dithering and optional CRT effect |
| Polyx orthographic | Per-view grid, cel ramps, per-object silhouettes and creases | Stepped or smooth pan, point upscale, full-resolution HUD |
| Polyx perspective | World-aligned texel captures and forward moving subjects | Depth-resolved splats, transition dither and optional atmospheric effects |

Keep **projection**, **render destination**, **sampling** and **material shading** independent.
`Camera.RenderMode` already selects main, always-on or texture output. Preserve that meaning.
A profile can request Standard or Polyx sampling. Polyx selects the grid for orthographic views
and texel splatting for perspective views. A standard camera can also be orthographic. Missing
settings in old projects resolve to Standard. Show the requested profile, effective settings,
estimated resources and any fallback in the Inspector.

## Frame architecture

```mermaid
flowchart TD
    S[Simulation and animated poses] --> C[Scene snapshot and camera dependencies]
    C --> V[Resolve profiles and build view plans]
    V --> B[Visibility, LOD, batches and shadow coverage]
    B --> L[Light lists and optional shadow maps]
    L --> F[Standard forward or clustered shading]
    L --> O[Polyx padded orthographic raster]
    L --> P[Polyx probe capture and texel shading]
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
format, intended use and clear, load, store or resolve behavior. Import the swapchain, feed images
and persistent histories explicitly. Treat intermediate images as transient. Build dependencies
from those declarations, reject undefined inputs and illegal feedback, remove passes without a
consumer, and derive barriers and lifetimes. Start with one graphics queue and an ordered pass
list. Add pooling first and alias memory only for compatible, non-overlapping lifetimes verified
under validation. Expose a frame view listing each pass, its inputs, outputs, timing and memory.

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
| [Renderer](../Source/Renderer.cpp) | Collect poses once. Derive camera-specific draws, cull conservatively, choose material variants and schedule the passes. Keep `RenderScene` reusable across views. |
| [Renderer module](../Source/ModuleRenderer3D.cpp) | Own persistent view resources and probe histories keyed by scene generation, camera token, destination and preview context. Release them on teardown, camera removal or mode change. |
| [Graphics](../Source/Graphics.cpp) | Own Vulkan images, descriptors, command recording, transitions and fence-based retirement. Accept pass attachment descriptions. Keep editor and Polyx policy outside this layer. |
| [Shader manager](../Source/ShaderManager.cpp) and [materials](../Source/Material.cpp) | Resolve compatible surface, capture and conventional variants. Share light and material inputs across techniques. |

Today `Renderer::DrawStack` runs inside an active `Graphics::BeginTarget` in the game, feed and
[Ember capture](../Source/EmberCapture.cpp) paths. The current backend rejects nesting, clears
attachments at begin and discards depth at end. Move pass planning above that boundary in all three
callers. The graph owns rendering scopes. The camera stack owns visual order.

1. Resolve the real output rectangle after aspect fitting. Discover feed dependencies using the same
   padded or probe visibility as drawing. Preserve the existing previous-image rule for cyclic
   feeds.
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

For private layers, explicitly write coverage or premultiplied alpha. Existing mesh draws normally
mask out alpha in `Graphics::DrawOptions`. A transparent clear could otherwise make a fully visible
character disappear during compositing. Keep opaque camera output and its existing alpha semantics
unchanged. Test a portrait over transparent black and a checkerboard.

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
| Color output or early/late depth writes | Sampled reads in fragment or compute for edges, clusters and effects |
| Compute light lists, visibility or splat data | Shader storage reads, plus indirect-command reads when a dispatch generates draws |
| Final color writes | Texture read for UI or feeds, or transfer read for player output before presentation |

End dynamic rendering before transitioning consumed attachments. Store data only through its last
reader. Match each barrier to its actual producer and consumer. If synchronization2 is used, query
and enable it explicitly or retain the existing barrier path. Extend pipeline keys with shader
version, pass layout, vertex layout, topology, attachment formats, sample count, winding, raster,
blend, depth and stencil state. Validate descriptor lifetimes when replacing resources.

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
CPU skinning as needed and orthographic rasterization where appropriate. For unavailable perspective
splatting, preserve perspective and offer ordinary rasterization with an explicit warning. Never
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

Update [CPU deformation](../Source/Skinning.cpp), [GPU skinning](../Source/Skinning.hlsl),
its embedded SPIR-V, buffer offsets and the current 32-byte stride assumption together. Handle
nonuniform and mirrored transforms, skinning, dual-quaternion CPU fallback and morph targets.
Reuse one evaluated pose across cameras, depth, shadows, color, motion, outlines and picking.
Retain the previous pose only for consumers that need motion. Avoid rebuilding unchanged base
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
| `Lightsteam/Toon` and Polyx surfaces | Shared bands, ramps, controlled highlights, rim, shadow thresholds and ink settings. Support constant and mapped inputs. |
| `Lightsteam/Flat`, `Lightsteam/VertexLit`, `Lightsteam/MatCap` | Face normals, per-vertex lighting or a view-oriented material capture texture. Let artists choose the cost and look per surface. |
| Custom HLSL | Author a surface that reuses lighting, or supply explicit vertex, fragment, full-screen and compute passes. Keep unlit and hand-painted work free of forced lighting. |

After testing the base PBR model on dielectric and metal spheres, add clear coat, anisotropy,
subsurface scattering and height/parallax as separately enabled features. Define the extra texture
and lighting cost of each. Compare roughness sweeps under a direct light and a calibrated sky.
Check neutral diffuse under uniform illumination, black metal without incoming light, emissive
values above one and grazing highlights. Check alpha-masked leaves in both color and shadow maps.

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
   documented light limit and a diagnostic. Give custom deformation or cutout shaders a clear
   warning when a required matching auxiliary pass is missing.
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

**Authoring proof.** Build a water material with opaque scene color and depth, an outline pass,
a compute-written texture and a full-screen palette effect in a game project. Verify they work
without engine source edits. A later visual Shader Graph should generate the same HLSL and metadata.
Start with typed surface inputs, textures, math, ramp and output nodes. Add reusable subgraphs,
custom functions and live previews. Map compiler errors back to nodes and check an exported graph
against an equivalent hand-written shader.

## Lighting and shadows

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

Start global illumination with baked indirect lighting. Add static contributor flags, lightmap UV
validation or generation, chart padding, atlas allocation and an editor bake that records surface,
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
On perspective Polyx, apply stable lighting and edge classification in probe space. Screen effects
can move relative to those texels. Make that tradeoff visible in preview.

### Anti-aliasing and temporal history

- **None** is the default for crisp Polyx and retro profiles. Keep jitter, linear upscaling and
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
| Instancing | Combine compatible meshes and materials with per-instance transform, normal basis, object ID and property data. Partition opposite winding. Use indirect submission where supported. | Repeat one mesh 10,000 times and compare draws, CPU time and pixels. Verify culling, picking, shadows and unique overrides per instance. |
| Mesh level of detail (LOD) | Select by projected size with hysteresis and optional dithered transitions. Allow authored shadow and probe LOD. Use logical pixels for Polyx. | Slow zooms avoid repeated switching. Observe silhouette stability in the main view, shadows and all probe faces. |
| Occlusion | Build a conservative hierarchical depth pyramid when beneficial. Start with bounds tests and keep uncertain or newly revealed objects visible. Reset stale visibility after a cut. | A corridor hides work while a rapid doorway turn reveals all geometry. Compare against occlusion disabled. |
| Transparency | Keep opaque, masked, blended and additive queues distinct. Add sorting layers and explicit priority. Sort blended objects back to front within a layer and include applicable emitters. Evaluate weighted order-independent transparency for intersecting surfaces. | Check overlapping glass, smoke, crossing geometry and dithered walls. Document approximation limits and added memory. |
| Streaming and animation | Budget texture uploads, reuse skinning output and cull animation conservatively across all active views. Add optional instanced particle billboards and soft depth fades. | Stream a scene during a camera cut. Track upload spikes, motion coherence, shadow-only casters and missing frames. |
| Pipeline preparation | Build common Vulkan state variants before first use. Persist a compatible driver pipeline cache and retain the independent shader artifact cache. Keep a safe rebuild path. | Compare cold, warm and invalid-cache starts. Measure first-use stalls after changing blends, sample count or a shader. |

If recording remains a measured CPU bottleneck, separate preparation of immutable draw lists from
submission. Introduce worker command pools per flight only after resource ownership and timing
justify them. Keep editor operations off rendering workers.

## Native Polyx

Enable Polyx on the existing Camera component. A view controls grid or probe sampling. Use the
common geometry, light and surface inputs for the appearance. The Scene camera stays independent,
with an explicit preview of the selected camera. All persistent state belongs to the individual
view, including isolated previews.

### Camera and object controls

- **Polyx profile** chooses the technique from projection by default. It owns palette and light
  ramps, outline rules, dither settings and defaults for both techniques. Allow a camera-local
  override for framing and resolution. A profile change should be undoable and show which cameras
  share the asset.
- **Orthographic** exposes visible rows, integer fit or fill, stepped or smooth pan, pixel zoom, and
  snapping while rotating. Start with 270 rows and smooth pan. Keep ordinary orthographic size
  available as a separate optical zoom.
- **Perspective** exposes face resolution, grid spacing in world units, transition distance and a
  diagnostic view of uncovered pixels. Show estimated memory before allocating. Label this path
  experimental until the moving-camera tests pass.
- **Mesh Renderer** chooses the inherited surface, a Polyx material override or conventional
  drawing. A render-only snap group can designate a shared pivot for a moving hierarchy. Optional
  yaw steps can use 45 degrees. Keep camera controls such as follow, orbit and free pan independent
  of the renderer.

**Example workflow.** Set an orthographic gameplay camera to Polyx, choose 270 rows and enable
smooth pan. Mark the player's root as the snap pivot for its body and equipment. Give the player an
ink outline and let the floor inherit the scene palette. Open a second, standard perspective view of
the same player in an inventory Render Texture. The portrait uses the original material and
continuous pose. Its camera never inherits the gameplay camera's rounding. Switching the gameplay
camera to perspective selects texel splatting without rebuilding the scene.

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

Use the visible logical height `H`, width `W = round(H × contentAspect)`, and world units per texel
`p = 2 × orthographicSize / H`. Use a fixed world anchor `A` and camera right and up vectors `R` and
`U`. For camera position `C`, compute in double precision where practical.

```text
q = (dot(C - A, R), dot(C - A, U)) / p
n = floor(q + 0.5)
r = q - n
drawCamera = C - p × (r.x × R + r.y × U)
```

Snap only the two projected axes. Preserve forward depth, clip planes and the simulation pose.
Anchor each calculation to the world so reversing direction or replaying a frame cannot accumulate
drift.

For smooth pan, add one guard texel per edge. For filters that need neighboring pixels, add the
combined sampling radius of the enabled effects to that guard. With total guard width `g` per
edge, expand the draw frustum and culling to `(W + 2g, H + 2g) × p`. This preserves the visible
world size when toggling smoothing or outlines. For an unzoomed image the crop starts at
`(g,g) + r` in source texels with positive Y up. For a zoomed crop of size `Z`, start at
`(paddedSize - Z) / 2 + r`. Convert Y once for Lightsteam's top-left output convention. In stepped
mode use a centered crop without the residual.

Choose the integer display scale that fits the visible grid and center any remaining bars. Use an
integer crop for pixel zoom in strict mode. In fill mode allow a fractional scale and indicate the
resulting uneven pixel widths. When the destination is smaller than the grid, show an explicit
reduced-resolution preview. Sample the source at output pixel centers with nearest filtering and
clamp.

At integer scale `k`, replace `r` in the smooth crop with `(floor(k × q + 0.5) - k × n) / k`.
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
relative bone transforms. Leave static scenery in its authored arrangement. Recompute inverse
matrices and transform or conservatively expand bounds for culling. Use the same visual pose in
depth, outline, picking and color passes.

Allow fixed-angle turns or a continuous orbit. During a continuous turn, suspend positional
quantization for the affected view and groups, then restore the grid at the final angle. Arbitrary
rotation changes projected coverage and can still shimmer. Keep this explicit in the preview.
[Animation](../Source/Animation.cpp) already evaluates stepped keys and [glTF
import](../Source/GltfImport.cpp) recognizes them. Preserve those paths before adding optional
pose-rate controls.

### Perspective Polyx with texel splatting

Perspective projects nearby and distant surfaces at different scales. A single camera offset cannot
stabilize both. Use [Dylan Ebert's texel splatting method](https://dylanebert.com/texel-splatting/)
for this branch. A probe is a point in the world that captures six square views around it. Each
captured surface sample, or texel, becomes a small patch in 3D. Turning the camera changes how we
see those patches while the sampling grid stays fixed. Newly revealed geometry, transitions between
grid cells, moving meshes and view-dependent highlights need explicit handling.

#### Proposed Lightsteam implementation

1. **Capture opaque surfaces.** Start with static, opaque Polyx geometry. Round the camera position
   to the nearest point of a fixed world grid using the profile's cell spacing. Keep the origin
   unchanged within the cell. Capture six world-aligned 90-degree faces at that point. Store face
   depth, packed normal, surface parameters and stable object/style ID. Reserve an invalid ID for
   empty texels. Reconstruct position from
   depth to save bandwidth. Cull each face independently of the display camera.
2. **Shade per texel.** Evaluate the shared Polyx diffuse ramp, shadows when available, palette and
   edge rules in compute. Read neighbors across cubemap faces. Keep camera-dependent shading
   separate. Start with a simple diffuse path so the experiment can proceed before general shadow
   mapping or Forward+.
3. **Project to the real camera.** For face ray `v` and positive face-axis depth `d`, use `origin +
   v × d / max(abs(v.x), abs(v.y), abs(v.z))`. Decode hardware depth first. Generate four corners at
   half-texel offsets using that same face depth. Draw instanced quads and limit edge expansion
   using neighbor depths and grazing angle. Test cracks and overlap independently.
4. **Fill newly visible surfaces.** Keep an eye probe at the real camera. Resolve grid and eye
   candidates using explicit coverage and depth in the display camera's coordinates. Prefer the grid
   for matching surfaces. Use the eye for missing coverage or a genuinely nearer blocker. The eye
   sample can shimmer. Show its coverage in the diagnostics.
5. **Cross grid boundaries.** Retain the previous grid capture, choose between valid old and new
   samples with a 4 × 4 ordered dither, then retire it. Update the eye every frame. Reuse unchanged
   captures and stagger refreshes of changing grids. Invalidate affected data for scene, material,
   light, layer or geometry changes. Reset transitions on teleports, scene loads or incompatible
   profile edits.
6. **Finish in camera space.** Write resolved color and projected depth. Draw conventional opaque
   actors, moving props and unsupported opaque materials against that depth. Sort blended emitters
   with glass and other translucent surfaces. Keep additive particles in their own queue.
   Each object has one owner for its visible surface. Moving subjects can still shimmer in this
   first version. Measure that separately before extending capture to dynamic geometry.

A probe stores just the nearest layer along a direction. Large grid cells reveal more missing
surfaces. Small cells cross boundaries more often. Expose both problems in a repeatable camera path
before choosing presets. Keep this data local to Polyx. A full-screen deferred renderer for every
game is unnecessary.

**Dynamic geometry experiment.** Reuse the current frame's skinned vertices for a separate,
refreshed dynamic capture. Composite dynamic and cached static samples by face depth before shading.
Clearing the dynamic layer must reveal the original static sample immediately. Compare this against
forward actors using a running character crossing a door, a moving platform and an opening gate.
Keep blended glass and particles in the sorted forward stage.

### Shading shared by both techniques

Implement a common HLSL surface evaluation library. Standard materials retain their own shaders.
Polyx can use a simple constant-color surface or a mapped surface with albedo, normal, smoothness
and emission. Adapt existing Lit fields and preserve Unlit colors by default. Supply tangents
through the mesh, import and skinning paths for authored normal maps. Give unsupported custom
materials a documented conventional draw path until they provide a capture variant.

| Artist control | Orthographic evaluation | Perspective evaluation |
| --- | --- | --- |
| Light bands and palette | Quantize diffuse lighting on the low-resolution world target | Apply the same ramp in probe texels using world-space lighting |
| Silhouette and crease lines | Compare depth, object IDs and normals before upscale | Compare adjacent probe samples across face boundaries. Resolve contact edges with forward actors separately |
| Per-object ink | Select a width in logical pixels and style by ID. Allow white daylight ink, black night ink or no ink | Select the same style by ID with width in probe texels. Projected width can vary |
| Fading a blocking wall | Use the same ordered cutout in coverage, depth and color so the character shows through | A single cached layer has no hidden character data. Draw participating blockers in the dynamic path and exclude them from static captures |
| Highlights, rim and atmosphere | Shade against the orthographic view direction. Apply optional grade before the HUD | Keep view-dependent terms out of cached diffuse lighting. Apply after reprojection with an explicit stability tradeoff |

Share the same surface library across terrain, vegetation and water. Add animated cloud shadows
using a directional light cookie and optional light shafts through the atmosphere pass. In the
prototype, use fully lit visibility until shadow maps are ready. Connect the shared clustered
lighting and shadow passes at milestones 5 and 6. Keep palette selection independent of the light
list source.

**Perspective resource budget.** Use six compatible views per capture image. Three probes × six
faces × 256² texels × 16 bytes is 18 MiB per perspective view. At 384² it is 40.5 MiB. This estimate
excludes shaded output, resolve targets, additional in-flight versions and allocation overhead.
Measure allocated memory and capture work before choosing presets. Standard and orthographic
cameras should allocate zero texel-splatting images. Reflection probes have a separate budget.

## Input, UI and preview contract

Use the **same view description** for drawing and coordinate conversion. Convert window or fitted
Game panel coordinates to output pixels, subtract the content rectangle origin, invert the exact
crop and scale, then unproject through the draw lens. Reverse those steps for world-to-screen.
Exclude bars from hit tests. Keep `Camera.PixelRect` in output coordinates and expose internal
dimensions separately. The perspective ray uses the actual eye.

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
| Light stress | Separated rooms, dense lights, glass, offscreen casters, moving sun and an exhausted shadow pool | Compare all-light, clustered and fallback outputs. Report accepted, culled and overflowing lights, shadow coverage and pass timings. |
| Dense outdoor scene | 10,000 repeated props, animated crowds, foliage, particles and streamed terrain | Draw calls, instance and triangle counts, memory, uploads, visible IDs and frame time with each optimization toggled. |
| Camera and post stack | HDR interiors and exteriors, glass, moving highlights, text, multiple cameras and cut transitions | Exposure, AA edges, motion trails, transparent depth, correct color conversion and HUD sharpness. |
| Orthographic Polyx | Tiled floor, moving rig and weapon, door, ink changes, occluding wall and a live standard portrait | Verify the 4× pan example, coverage at negative half-steps, matching thesis figures 39 and 42, rays within one output pixel and unchanged gameplay replay. |
| Perspective Polyx | Static rotation, doorway traversal, thin rails, moving gate and actor, rapid grid reversals and teleports | Compare a plain low-resolution perspective camera on the same path. Record texel identity, uncovered pixels, eye fallback fraction, seam errors, actor shimmer and peak probe memory. |

Record deterministic camera paths and fixed frame inputs. For static scenes compare aligned pixels
and object IDs. For motion compare the same surface after reprojection and exclude intentional
disocclusions from the stability score. Report disocclusion separately. Match gameplay transforms,
collisions and animation events with Polyx enabled and disabled.

### Performance and reliability

Capture the baseline before changing behavior. Fix the hardware, driver, build, viewport, content
and camera path for each comparison. Record median, 95th and 99th percentile CPU and GPU frame
times, individual pass times, shader compilation, peak GPU allocation and upload traffic. Compare
cold starts, warmed runs and several camera counts. Agree on target budgets from those results
before setting quality defaults. No performance results are claimed here.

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
3. Use the same scheduling for the player, Game view, Render Textures and [isolated simulation
   captures](../Source/EmberCapture.cpp). Compare live Game captures with the visible panel. Verify
   isolated rendering cannot alter live histories, targets or camera state.
4. Include profiles, overrides, ramps, textures and referenced shaders in [game
   export](../Source/GameBuilder.cpp). Package specialized GPU kernels with the runtime. Invalidate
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
experiment. Promote perspective Polyx after reviewing disocclusion, motion and cost on target
hardware. Keep visual Shader Graph authoring, a fully dynamic indirect-light solution and any
future deferred path as separate decisions with their own evidence.
