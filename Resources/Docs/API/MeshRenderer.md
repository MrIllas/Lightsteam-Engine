# MeshRenderer

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Draws the assigned [Mesh](Mesh.md) with the owner's [Material](Material.md). Use `enabled` to control visibility. Assign meshes in the Inspector or during Play.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
if (renderer?.Mesh != null) Debug.Log(renderer.Bounds.Size);
```

## Mesh

`Mesh Mesh { get; set; }`

The mesh used by this renderer. Assign another mesh to change the geometry or null to clear it. A model's UUID differs from its mesh asset UUID.

## Transparent ordering

`SortingLayer` and `SortingOrder` are integers from −32768 to 32767. Both default to zero. Transparent meshes and [billboard emitters](ParticleEmitter.md#rendering) with a higher layer draw later. Within a layer a higher order draws later. For example, give a glass pane order 1 and a mist effect order 0 to draw the glass over the mist.

Ties draw back to front using depth along the camera's forward axis in both perspective and orthographic views. Each mesh sorts by the center of its bounds. Each billboard particle sorts by its own position. Intersecting meshes can still need explicit ordering or separate mesh sections. The object's visibility layer and opaque depth testing remain independent of these settings.

## Material

`Material Material { get; set; }`

Reading this property creates a private copy of the assigned [Material](Material.md) on first use. Later reads return that same instance. It returns null when no material is available. Replace the assignment or remove the renderer to release its copy. While you edit, gizmo callbacks cannot create the copy. Use `SharedMaterial` there.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
var paint = renderer?.Material;
if (paint != null && paint.HasProperty("color"))
    paint.Color = Color.Red;
```

## SharedMaterial

`Material SharedMaterial { get; set; }`

Returns the current material without copying it. Changes affect all renderers using that instance during Play. After reading `Material`, this renderer's current material is its private copy. Assigning either property replaces the current binding. Assign null to clear it.

## Property overrides

Change one renderer without copying its material. Use `SetFloat`, `SetInt`, `SetColor`, `SetVector` or `SetTexture` with a property name and a matching value. The corresponding `GetFloat`, `GetInt`, `GetColor`, `GetVector` and `GetTexture` read the override or fall back to the material value. Use `ClearOverride(string name)` for one property or `ClearOverrides()` for all of them.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
if (renderer?.SharedMaterial?.HasProperty("color") == true)
    renderer.SetColor("color", Color.Red);
```

## Shading

Choose Lit, PBR, Cel, Flat or a custom shader on the [material](../Assets/Materials.md).
Each mesh uses the [project pipeline](Graphics.md#pipeline). A custom shader can
read the view's pipeline with `GetSurfaceStyle()`. Rasterized returns 0,
Ray-tracing returns 1 and Polyx returns 2. Changing graphics profiles within
a pipeline keeps the material and shader.

## CastShadows

`bool CastShadows { get; set; }`

Enabled by default. Allow this mesh to cast a shadow when a [Light](Light.md) renders shadow maps.

## ReceiveShadows

`bool ReceiveShadows { get; set; }`

Enabled by default. Allow compatible lit shaders to darken this surface where it is in shadow.

## PolyxSnap

`PolyxSnap PolyxSnap { get; set; }`

In Polyx, the active [graphics profile](../Editor/Project-Settings.md#graphics)
sets the grid for all game cameras. Each camera with [Pixel Snapping](Camera.md#pixelsnapping)
enabled snaps the rendered pose using its own lens and the shared grid settings. Turning snapping off on the camera bypasses these settings and yaw steps for that view. Scripts, physics and animation keep their precise world transforms.

| Setting | Pivot |
| --- | --- |
| `Automatic` | This object or its driving rig, rigid body or character controller. A rig and its attachments share one correction, including motion from an animated root. |
| `Self` | This object and its children. A skinned mesh uses its rig. |
| `Parent` | The parent and its descendants. |
| `Root` | The top-level group. |
| `Off` | Leave this renderer at its continuous position. |

`Automatic` is the default. Choose `Off` to keep a particular mesh unsnapped.

## PolyxYaw

`float PolyxYaw { get; set; }`

Yaw step in degrees for the selected snap group. Use 0 to keep free rotation or 45 for eight directions. Accepts finite values from 0 to 360.

## Ink

`InkMode Ink { get; set; }`

Add the [Outline](PostProcessing.md#outline) effect to the scene to draw lines. Choose `InkMode.Camera` (0,
the default) for the color of the effect, `Off` (1) to omit this mesh, `Black` (2) for dark
lines, or `White` (3) for contrast against a dark background. The setting belongs to
each mesh renderer, so two objects sharing a material can use different ink.

The ink pass skips transparent materials. Use an opaque material with a cutout for
a shaped edge. Per-mesh control requires an independent camera layer with readable depth
and high dynamic range support. See [Outline](PostProcessing.md#outline) for normal edges and layer restrictions.

## PolyxStatic

`bool PolyxStatic { get; set; }`

Defaults to true in Polyx. Rasterized and Ray-tracing return `false` and ignore writes. Eligible opaque geometry can contribute to the Polyx texel probe in both projections, including meshes in snap groups. Set this to false on moving props and characters.

## Reveal

`PolyxReveal Reveal { get; set; }`

Set `PolyxReveal.Target` (1) on an object that should stay visible and `PolyxReveal.Blocker` (2) on walls that may hide it. Enable [Camera.WallFade](Camera.md#wallfade) on the Polyx camera. The default, `PolyxReveal.Off` (0), leaves the mesh out of the effect.

## SetLods

`void SetLods(params MeshLod[] levels)`

Assign lower-detail meshes for a static renderer. Supply a mesh and a positive, finite pixel height for each level in decreasing order. Skinned renderers and invalid heights are rejected. Call `SetLods()` with no arguments to remove the alternatives.

Each camera measures the projected height of the original bounds. Polyx uses the logical pixel grid. The first selection uses the supplied heights. Later switches allow a 10% margin on either side to avoid flicker. A missing or unavailable mesh falls back to the next finer one. Rendering keeps the same material, original `Mesh` and collision geometry.

Assign the two optional meshes in the Inspector on this behaviour.

```csharp
public Mesh medium, far;

public override void Start()
{
    var renderer = gameObject.GetComponent<MeshRenderer>();
    if (renderer == null || medium == null || far == null) return;
    renderer.SetLods(new MeshLod(medium, 180f), new MeshLod(far, 60f));
}
```

## GetLods

`MeshLod[] GetLods()`

Returns the assigned `Mesh` and `Pixels` for each alternative. The array is empty when there are no alternatives. Each camera keeps its current choice separately.

## Bounds

`Bounds Bounds { get; }`

The world-space axis-aligned box enclosing the assigned mesh using the current transform. Pass this [Bounds](Bounds.md) to [Camera.IsVisible](Camera.md#isvisible) for a frustum test. Without a mesh its size is zero.

## See also

[Mesh](Mesh.md) · [C# behaviours](../Scripting/Behaviours.md)
