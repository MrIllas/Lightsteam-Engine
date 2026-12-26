# CameraAspect

**Namespace**  `Lightsteam`
**Underlying type**  int

Proportions of the image of a [Camera](Camera.md#aspectmode). A fixed value leaves bars when the viewport has another shape.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
Camera.Main.AspectMode = CameraAspect.Widescreen16x9;
```

## Automatic

`Automatic = 0`

Fills the viewport. The default value.

## Widescreen16x9

`Widescreen16x9 = 1`

Width to height of 16:9.

## Widescreen16x10

`Widescreen16x10 = 2`

16:10.

## Standard4x3

`Standard4x3 = 3`

4:3.

## Ultrawide21x9

`Ultrawide21x9 = 4`

21:9.

## Square

`Square = 5`

1:1.

## Custom

`Custom = 6`

Uses [CustomAspect](Camera.md#customaspect).

## See also

[Camera](Camera.md)
