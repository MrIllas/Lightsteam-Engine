# Space

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects the axes for [Transform.Translate](Transform.md#translate) and [Transform.Rotate](Transform.md#rotate).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
transform.Rotate(Vector3.Up * 90f * WorldTime.DeltaTime, Space.Self);
```

## World

`World = 0`

The axes of the scene.

## Self

`Self = 1`

The axes of the object, which turn with it.

## See also

[Transform](Transform.md)
