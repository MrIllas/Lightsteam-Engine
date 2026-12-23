# Shaders

Lightsteam renders with Vulkan. **Library > New > Shader** creates a combined GLSL document. Edit it in [Code Editor](../Editor/Code-Editor.md). The compiler selects each stage with a macro, normalizes GLSL to version 450 and generates SPIR-V.

## Vertex and fragment stages

The built-in mesh layout uses position at location 0, normal at 1 and texture coordinates at 2. Multiply by Model, View and Projection to place a vertex in clip space. Inputs use 32-bit floating scalars or vectors of two to four components. Match vertex outputs and fragment inputs by name and type. The fragment stage writes one vec4 at location zero. Camera output is opaque even when a shader returns fractional alpha. Sampled textures keep their original alpha.

```glsl
#version 450
#ifdef VERTEX_PROGRAM
layout(location = 0) in vec3 aPos;
uniform mat4 Projection;
uniform mat4 View;
uniform mat4 Model;
void main()
{
    gl_Position = Projection * View * Model * vec4(aPos, 1.0);
}
#endif
#ifdef FRAGMENT_PROGRAM
uniform vec4 tint;
out vec4 FragColor;
void main()
{
    FragColor = tint;
}
#endif
```

Set `tint` to a visible value such as (1, 0.5, 0.2, 1) in the material. The example uses a flat color, so normals and texture coordinates are optional.

## Supported uniforms

Use individual declarations of `bool`, `int`, `uint`, `float`, `double`, `vec2`, `vec3`, `vec4`, `mat4` or `sampler2D`. Uniform arrays and custom resource blocks are unsupported. Reusing the same name with different types across stages is an error. For a texture, pass matching UV coordinates between stages and sample with `texture(texture_albedo, uv)`.

Reserve `Model`, `View` and `Projection` for `mat4` and `LssTime` for `float`. The time value is shared by all draws in a frame. It follows scaled game seconds in Play, freezes on pause, advances on a tick and returns to the editor clock on Stop. A simulated preview uses its captured time. Double precision requires a GPU with shader float64 support.

## Build errors

Check the [Console](../Editor/Console.md) for the first stage failure. The exporter compiles saved GLSL and packages shader binaries. Save the source before exporting. A failed recompile leaves the live program in place. A compatible reload restores material fields by name and type. The editor rebuilds stale caches from source. The player reads LSV1 modules with a checked interface, including compatible packages without the newer cache version. Keep older builds together with their original data if validation rejects a legacy package.

[Materials](Materials.md) · [Building games](../Building/Export.md)
