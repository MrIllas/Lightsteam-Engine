# Materials

A material connects a mesh to a shader and its uniform values. **Library > New > Material** creates a material asset. Assign the asset to the object's material component in the [Inspector](../Editor/Inspector.md).

## Uniforms

Choose a [shader](Shaders.md) and edit its reflected values. A sampler expects a texture. A color passed through `SetColor` expects a four-component vector. The name and type must agree with the shader declaration, including capitalization.

## Runtime example

Assign a [MaterialAsset](../API/MaterialAsset.md) field in the Inspector to switch a component to another material at runtime. Setting `Material.Asset` initializes that object's private uniform values from the new asset. Use `Properties` to list the shader's reflected names.

Inside a behaviour callback, the following example reads and increases a float uniform named `amount`. Use the getter matching the shader declaration. `HasProperty` checks only the name.

```csharp
var material = gameObject.GetComponent<Material>();
if (material != null && material.HasProperty("amount"))
    material.SetFloat("amount", material.GetFloat("amount") + 0.25f);
```

Save authoring changes before building. Runtime overrides disappear after Stop. If a value has no effect, verify that the shader reads it, that compilation succeeded and that the object uses the intended material.

[Material API](../API/Material.md) · [MeshRenderer](../API/MeshRenderer.md)
