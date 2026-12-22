# Shaders

Lightsteam renders with Vulkan. **Library > New > Shader** creates a combined GLSL document. Edit it in [Code Editor](../Editor/Code-Editor.md). The compiler selects each stage with a macro, normalizes GLSL to version 450 and generates SPIR-V.

## Vertex and fragment stages

The built-in mesh layout uses position at location 0, normal at 1 and texture coordinates at 2. Multiply by Model, View and Projection to place a vertex in clip space. The fragment stage writes a color.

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

## Build errors

Check the [Console](../Editor/Console.md) for the first stage failure. The exporter compiles saved GLSL and packages shader binaries. Save the source before exporting.

[Materials](Materials.md) · [Building games](../Building/Export.md)
