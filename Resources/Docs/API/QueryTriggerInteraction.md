# QueryTriggerInteraction

**Namespace**  `Lightsteam`
**Underlying type**  int

Controls whether [Physics](Physics.md) queries include colliders marked **Is Trigger**. Queries against renderer meshes and bounds ignore this setting.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var ray = new Ray(transform.Position, transform.Forward);
if (Physics.Raycast(ray, queryTriggerInteraction: QueryTriggerInteraction.Ignore))
    Debug.Log("Hit a solid shape");
```

## UseGlobal

`UseGlobal = 0`

Uses [Physics.QueriesHitTriggers](Physics.md#querieshittriggers). This is the default.

## Ignore

`Ignore = 1`

Excludes trigger shapes from this query.

## Collide

`Collide = 2`

Includes trigger shapes regardless of the global setting.

## See also

[Physics](Physics.md) · [Collider](Collider.md)
