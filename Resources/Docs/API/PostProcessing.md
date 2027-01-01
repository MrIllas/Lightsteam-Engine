# PostProcessing

**Namespace**  `Lightsteam`
**Inherits**  System.Object

The post-processing effects of the current scene. Add effects in the
[Post-Processing](../Editor/Post-Processing.md) window. Scripts can switch them, change their
values or replace the whole asset, but not add or remove effects. Changes last until Stop.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
if (PostProcessing.TryGet(out Bloom bloom)) bloom.Intensity = 2;
if (PostProcessing.TryGet("CRT", out PostEffect crt)) crt.Enabled = false;

foreach (PostEffect effect in PostProcessing.Effects)
{
    Debug.Log($"{effect.Name}: {(effect.Enabled ? "on" : "off")}");
}
```

## Effects

`static PostEffect[] Effects { get; }`

Every effect in the asset in drawing order, including those that are off. Your own full-screen
materials are [MaterialEffect](#materialeffect). The array is empty when the scene has no asset. A
material that was deleted from the project is left out.

## TryGet

`static bool TryGet<T>(out T effect) where T : PostEffect`

`static bool TryGet(string name, out PostEffect effect)`

Finds an effect by its class, or by the name of a built-in effect or material. Returns false when the
asset does not have it.

## Profile

`static PostProcessingProfile Profile { get; set; }`

The asset that supplies the effects, or null when there is none. Assign another asset to replace
every effect at once, for example underwater. Assign null to return to the project default. Declare a
`PostProcessingProfile` field in a script to choose the asset in the Inspector.

## PostEffect

`string Name { get; }`

`bool Enabled { get; set; }`

The base class of every effect. Turning an effect off keeps its values. A value outside its range,
and any change outside Play, throws `InvalidOperationException`.

## Built-in effects

| Class | Values | Polyx |
| --- | --- | --- |
| `Exposure` | `Stops` from -16 to 16, `Automatic`, `AdaptationRate` from 0.1 to 20, `LocalExposure` from 0 to 1 | Yes, without `LocalExposure` |
| `ToneMapping` | Only `Enabled` | Yes |
| `Bloom` | `Intensity` from 0 to 5, `Threshold` from 0 to 100 | Yes |
| `WhiteBalance` | `Temperature` and `Tint` from -1 to 1 | Yes |
| `ColorAdjustments` | `Saturation` and `Contrast` from 0 to 2. One is neutral. | Yes |
| `LiftGammaGain` | `Lift` from -1 to 1, `Gamma` from 0.1 to 4 and `Gain` from 0 to 4 for each channel | No |
| `ColorLookup` | `Texture`, `Intensity` from 0 to 1 | No |
| `DepthOfField` | `Intensity` from 0 to 1, `FocusDistance` in metres | No |
| `MotionBlur`, `ChromaticAberration`, `FilmGrain` | `Intensity` from 0 to 1 | No |
| `LensDistortion` | `Intensity` from -1 to 1 | No |
| `Vignette` | `Intensity` from 0 to 1 | Yes |
| `OutlineEffect` | See [Outline](#outline) | Yes |
| `ColorReduction` | See [ColorReduction](#colorreduction) | Yes |

With `Automatic`, the engine measures the picture and `Stops` corrects the result. Higher adaptation
rates respond faster. See [Camera.ResetExposure](Camera.md#autoexposureactive) for a sudden cut.

A lookup texture is a linear RGB strip of width N² and height N, with N between 2 and 128. Red varies
fastest and blue selects the tile. `Camera.LutActive` tells whether the texture is valid.

## Outline

The `OutlineEffect` class draws lines around objects. Its name differs because `Lightsteam.UI.Outline`
is a UI component.

| Property | Range and behavior |
| --- | --- |
| `int LayerMask` | Selects object layers. The default `-1` selects everything and `0` selects nothing. Combine named layers with [LayerMask.GetMask](LayerMask.md#getmask). |
| `float Opacity` | Line strength from 0 to 1 |
| `int Width` | 1 to 4 pixels of the camera grid. At 4x enlargement, a two-pixel line spans eight output pixels. |
| `Color Color` | sRGB line color for renderers with `InkMode.Camera`. Alpha is ignored. |
| `float Crease` | Also draws lines where surface normals differ by 1 to 180 degrees. Try 45 for sharp corners. 0 turns creases off. |

For example, `outline.LayerMask = LayerMask.GetMask("Default", "Water");` outlines just those layers.
Override the color or exclude a selected mesh with [MeshRenderer.Ink](MeshRenderer.md#ink).
Excluded meshes still occlude outlines. Layer filtering, per-mesh ink and crease lines require
readable depth and high dynamic range support. If the ink pass is unavailable, a filtered outline
is skipped. With **Everything**, cameras sharing a `DontClear` layer use a depth outline. This
fallback skips outlines during Polyx wall fade to avoid tracing cutouts.

## ColorReduction

| Property | Range and behavior |
| --- | --- |
| `int Levels` | 2 to 256 levels per channel. 0 keeps full color. |
| `Color[] Palette` | Up to 16 sRGB colors for the picture and its outlines. A palette takes precedence over `Levels`. Assign null or an empty array to clear it. |
| `float Dither` | 0 picks the closest color. Higher values, up to 1, mix in the second closest with a 4 by 4 pattern on the camera grid. |

Reading `Palette` returns a copy, so assign the array back after editing it. The game UI keeps its own
colors. With orthographic grid snapping, the dither pattern stays aligned to the world as you pan.

```csharp
if (PostProcessing.TryGet(out ColorReduction colors))
{
    colors.Palette = new[]
    {
        new Color(.09f, .08f, .17f),
        new Color(.26f, .34f, .47f),
        new Color(.72f, .56f, .45f),
        new Color(1f, .91f, .72f)
    };
    colors.Dither = .5f;
}
```

## MaterialEffect

`Material Material { get; }`

`bool AfterGrading { get; set; }`

A [full-screen material](../Assets/Shaders.md#fullscreen-post-effects). Change its look through
`Material`, for example `effect.Material.SetFloat("brightness", .5f)`. Other scenes that use the same
material share its values. While `AfterGrading` is false, the effect draws before the built-in
effects on the unprocessed picture. While true, it draws after them on the finished picture.

## See also

[Camera.PostProcessing](Camera.md#postprocessing), [Post-Processing window](../Editor/Post-Processing.md)
