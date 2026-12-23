# Materials

A material is an asset that stores a [shader](Shaders.md) and its property values. **Library > New > Material** creates one with the Lightsteam/Lit shader. Assign it to the **Mesh renderer** component in the [Inspector](../Editor/Inspector.md).

## Editing

Select an object to edit its material in the Inspector. Changes appear immediately, can be undone and are saved with the project. They affect every object that uses the material. Materials in Packages are read-only.

A material can override the shader's blend, cull and depth write states. Switching shaders keeps values whose names the new shader does not use, so they return if you switch back.

Legacy scenes and materials use an incompatible format. Keep backups and rebuild these assets before using them in the current engine.

## Scripts

`MeshRenderer.SharedMaterial` returns the currently assigned material. Editing a shared asset affects every object using it. Reading `MeshRenderer.Material` creates a private copy on first use. Both properties then refer to that copy on this renderer. Play changes reset on Stop. See the [Material API](../API/Material.md) for typed accessors and render state overrides.

To tint one object that uses Lightsteam/Lit, edit its private copy.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
renderer.Material.SetColor("color", Color.Red);
renderer.Material.SetFloat("smoothness", 0.8f);
```

To replace the surface with transparent glass, assign a new runtime material.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
var glass = new Material(Shader.Find("Lightsteam/Unlit"));
glass.Blend = BlendMode.Alpha;
glass.Color = new Color(0.6f, 0.8f, 1f, 0.4f);
glass.DepthWrite = false;
renderer.SharedMaterial = glass;
```

A setter fails if the shader has no property with that name or the type does not match. Check with `HasProperty`.

[Shaders](Shaders.md) · [MeshRenderer](../API/MeshRenderer.md)
