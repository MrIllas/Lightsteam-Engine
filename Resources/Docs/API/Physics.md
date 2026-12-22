# Physics

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Query active scene objects from engine callbacks. Queries read the current transforms of committed objects. A GameObject created during a callback joins the scene after LateUpdate. Use [Inspector](../Editor/Inspector.md#colliders) to attach query shapes. The engine does not simulate rigid bodies or send contact events.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var mouse = Input.MousePosition;
var camera = Camera.Main;
if (camera != null && mouse.X >= 0 && Input.GetMouseButtonDown(MouseButton.Left))
{
    var ray = camera.ScreenPointToRay(mouse);
    if (Physics.Raycast(ray, out var hit, 100))
    {
        Debug.Log(hit.GameObject.Name);
        Debug.DrawLine(ray.Origin, hit.Point, Color.Green, 1);
    }
}
```

## Query options

Use world coordinates and distances in scene units. Direction is normalized automatically. A zero direction or negative distance yields no hits. The layerMask argument takes a bitmask, such as `LayerMask.GetMask("Default", "Water")`.

The default [target](RaycastTarget.md) tests enabled colliders. A ray starting inside a box, sphere or capsule ignores that shape. Use `RaycastTarget.MeshBounds` for coarse renderer picking or `RaycastTarget.MeshTriangles` for precise triangle hits. Both renderer modes ignore trigger flags and require an enabled renderer with a mesh.

## Raycast

`static bool Raycast(Vector3 origin, Vector3 direction, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

`static bool Raycast(Ray ray, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

`static bool Raycast(Vector3 origin, Vector3 direction, out RaycastHit hitInfo, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

`static bool Raycast(Ray ray, out RaycastHit hitInfo, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

Returns true for the nearest hit within maxDistance. Use an overload with `out RaycastHit` to receive the hit details. The maximum distance defaults to unlimited.

## RaycastAll

`static RaycastHit[] RaycastAll(Vector3 origin, Vector3 direction, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

`static RaycastHit[] RaycastAll(Ray ray, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

Returns an array ordered nearest first with one hit per matching shape or renderer. A compound object can contribute multiple hits. A miss returns an empty array.

## RaycastNonAlloc

`static int RaycastNonAlloc(Vector3 origin, Vector3 direction, RaycastHit[] results, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

`static int RaycastNonAlloc(Ray ray, RaycastHit[] results, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

Writes the nearest hits in distance order into the supplied array and returns the count written. Read only the first count elements. A full buffer can omit more distant hits. Reuse the array for frequent queries. Native query processing and reading object wrappers can still allocate.

## Linecast

`static bool Linecast(Vector3 start, Vector3 end, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

`static bool Linecast(Vector3 start, Vector3 end, out RaycastHit hitInfo, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

Tests the segment from start to end, including the endpoint. Returns true on a hit. The overload with `out RaycastHit` supplies the nearest hit.

## QueriesHitTriggers

`static bool QueriesHitTriggers { get; set; }`

Controls the default treatment of triggers. Starts true for a new Play session. Set [QueryTriggerInteraction](QueryTriggerInteraction.md) to Ignore or Collide for a single call to override this flag.

## DefaultRaycastLayers

`const int DefaultRaycastLayers = ~IgnoreRaycastLayer`

Default mask for all queries. Includes every layer except layer 2.

## IgnoreRaycastLayer

`const int IgnoreRaycastLayer = 1 << 2`

Mask containing only the reserved Ignore Raycast layer.

## AllLayers

`const int AllLayers = ~0`

Mask that includes all 32 layers.

## See also

[Ray](Ray.md) · [RaycastHit](RaycastHit.md) · [LayerMask](LayerMask.md) · [Collider](Collider.md) · [Camera](Camera.md)
