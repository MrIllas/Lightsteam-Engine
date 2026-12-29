# Rendering and shading skills for Lightsteam

Keep `$vulkan`, `$game-engine-architecture`, `$shader-programming` and
`$karpathy-guidelines`. Add the eight specialist skills below to improve lighting,
material accuracy, temporal stability and GPU performance. This document records
recommendations only. It does not install or activate any skills.

The priorities follow the [Standard 3D roadmap](Standard3DGraphicsRoadmap.md#forward-ray-lighting-follow-up).
On the RTX 3060, native 1080p Meadow measured 24.77 ms at the 95th percentile
with all three ray effects active, above the 16.67 ms target. Medieval Village
still showed noise near bright emitters and differences between repeated raster
captures. Those problems need different tools.

## Recommended installation order

| Priority | Skill | First use in Lightsteam |
| --- | --- | --- |
| 1 | [Denoising, TAA & Upscaling](https://github.com/rustcircle/c101/tree/main/.claude/skills/denoising-taa-upscaling) | Check motion vectors, history rejection and ghosting around moving foliage. Evaluate diffuse bounce, glossy reflections and shadows separately. |
| 2 | [PBR Microfacet BRDF](https://github.com/rustcircle/c101/tree/main/.claude/skills/pbr-microfacet-brdf) | Test the [shared GGX shader](../Source/SpecularBRDF.hlsli) for energy loss on rough metals, grazing-angle response and sampling accuracy. |
| 3 | [Real-Time Global Illumination](https://github.com/rustcircle/c101/tree/main/.claude/skills/realtime-global-illumination) | Measure light leaking through walls and how quickly [irradiance probes](../Source/DynamicIrradiance.cpp) respond to moving lights. Evaluate coverage in larger scenes. |
| 4 | [NVIDIA Physically Based Renderer Validation](https://github.com/NVIDIA-Omniverse/omniverse-labs/tree/main/projects/nanousd-labs/agentic-skills/physically-based-renderer-validation) | Compare material inputs, shadow visibility, direct light and indirect light individually against controlled references before adjusting exposure. |
| 5 | [GPU Debugging & Profiling](https://github.com/rustcircle/c101/tree/main/.claude/skills/gpu-debugging-profiling) | Profile Meadow at native resolution. Separate foliage overdraw, opaque shading, visibility, ray queries and synchronization costs. |
| 6 | [Real-Time Shadows](https://github.com/rustcircle/c101/tree/main/.claude/skills/realtime-shadows) | Check cascade stability, bias and soft shadows. Verify that cutout foliage casts consistent shadows in raster and ray paths. |
| 7 | [Color Pipeline & Tonemapping](https://github.com/rustcircle/c101/tree/main/.claude/skills/color-pipeline-tonemapping) | Validate exposure, texture color spaces, tone mapping and display conversion with grey ramps and reference color patches. Prepare for HDR displays. |
| 8 | [NVIDIA Renderer Image Comparison Testing](https://github.com/NVIDIA-Omniverse/omniverse-labs/tree/main/projects/nanousd-labs/agentic-skills/renderer-image-comparison-testing) | Reproduce the Village differences at matching frame numbers. Keep Lightsteam regression images separate from matched Unity HDRP references. |

The two NVIDIA skills answer different questions. Image comparison tests whether
the renderer repeats a result. Physical validation tests whether that result makes
sense under known lighting. Both are necessary before claiming HDRP parity.

## Add when the work calls for it

| Skill | When it becomes useful |
| --- | --- |
| [Raster Pipeline Architecture](https://github.com/rustcircle/c101/tree/main/.claude/skills/raster-pipeline-architecture) | Profiling points to clustered light culling, visibility, draw submission or a need for GPU-driven rendering. Keep the Forward+ architecture. |
| [Importance Sampling, MIS & ReSTIR](https://github.com/rustcircle/c101/tree/main/.claude/skills/importance-sampling-mis-restir) | Small emissive surfaces or many lights produce high variance. Check sample selection and weighting before adding more filtering. |
| [NVIDIA Shader Host Layout Sync](https://github.com/NVIDIA-Omniverse/omniverse-labs/tree/main/projects/nanousd-labs/agentic-skills/renderer-shader-host-layout-sync) | Changing shared C++ and HLSL structures or descriptor bindings. Verify member offsets and array strides against compiled shaders. |

At review time the view buffer occupied 16,336 bytes, leaving 48 bytes under
the [engine's 16,384-byte limit](../Source/ProgramReflection.cpp). Recheck the
layout before extending it.

## Keep as references

- [Computer Graphics](https://github.com/rustcircle/c101/tree/main/.claude/skills/computer-graphics)
  provides a useful index. Its broad activation criteria overlap with the specialist skills.
- [Alexander Pino's Physically Based Rendering](https://github.com/alexanderpino/skills/tree/main/physically-based-rendering)
  covers OpenPBR, material translation and subsurface scattering. Check its
  [energy compensation example](https://github.com/alexanderpino/skills/blob/main/physically-based-rendering/references/realtime-rasterization.md#L65-L81)
  before using it. The example uses the view angle twice. The general
  [Kulla–Conty formula](https://blog.selfshadow.com/publications/s2017-shading-course/imageworks/s2017_pbs_imageworks_slides_v2.pdf#page=14)
  uses separate light and view angles.
- The [NVIDIA catalog](https://github.com/NVIDIA-Omniverse/omniverse-labs/blob/main/projects/nanousd-labs/agentic-skills/CATALOG.md)
  also covers NanoUSD, simulation and backend ports. Install those skills selectively
  if Lightsteam takes on that work.

The review independently integrated the GGX single-scattering response and
reproduced all twelve [c101 reference values](https://github.com/rustcircle/c101/blob/main/.claude/skills/pbr-microfacet-brdf/SKILL.md#L167-L174)
within 0.00005. That checks the reference table. To verify Lightsteam itself,
compare actual shader output against those values using the
[numerical test harness](https://github.com/rustcircle/c101/blob/main/.claude/skills/pbr-microfacet-brdf/references/numpy-harness.md).

## Codex installation notes

Keep each complete skill directory, including `references/` and `agents/` where
present. The supporting files contain examples, numerical tests and activation metadata.

The review compared the skill metadata with the rules in the local
`skill-creator/scripts/quick_validate.py`. The validator could not run because
PyYAML was unavailable. These findings concern that validator's rules only.

- **c101** uses a top-level `when_to_use` field that the validator does not accept.
  Fold the relevant triggers into `description` and omit the extra field in the local copy.
- **Pino** has a 1,058-character description. Shorten it to 1,024 characters or
  fewer if installing it later.
- **NVIDIA** uses recognized fields and descriptions within the limit in the
  reviewed skills.

## Proposed Lightsteam skill

A future `$lightsteam-rendering` skill should connect the specialist guidance to
the [rendering and shading plan](RenderingAndShadingPlan.md). It should preserve
the following decisions.

- Use Forward+ exclusively, with optional hardware ray queries and raster fallbacks.
- Keep PBR, Cel and custom HLSL independent of Polyx snapping and texel splatting.
- Use the [shader library](../Resources/Docs/Assets/Shaders.md) and editable shader
  templates. Shader Graph is outside the engine plan.
- Follow Lightsteam's resource ownership, lifecycle and editor/runtime boundaries.
- Measure warmed Release players on the RTX 3060. Report native and upscaled
  results separately and follow the [rendering validation guide](RenderingValidation.md).
