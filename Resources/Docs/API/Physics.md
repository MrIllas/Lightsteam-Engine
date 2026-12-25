# Physics

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Query the scene and change physics settings from engine callbacks. Queries read the current transforms of committed objects. A GameObject created during a callback joins the scene after LateUpdate. Use [Inspector](../Editor/Inspector.md#colliders) to attach shapes.

Add a [Rigidbody](Rigidbody.md) to move an object with physics, a [CharacterController](CharacterController.md) for players, and a [Joint](Joint.md) to connect bodies. Physics runs 60 steps per second. After each step the [collision and trigger callbacks](Behaviour.md#oncollisionenter) run.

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

Use world coordinates and distances in metres. Direction is normalized automatically. A zero direction or negative distance yields no hits. The layerMask argument takes a bitmask, such as `LayerMask.GetMask("Default", "Water")`.

The default [target](RaycastTarget.md) tests enabled colliders. A ray starting inside a box, sphere or capsule ignores that shape. A shape cast ignores the colliders that it touches at the start. Use `RaycastTarget.MeshBounds` for coarse renderer picking or `RaycastTarget.MeshTriangles` for precise triangle hits. Both renderer modes ignore trigger flags and require an enabled renderer with a mesh.

Rays, lines and shape casts skip layer 2 by default, and so do the `Check` methods. The `Overlap` methods include every layer by default. A null box rotation means no rotation.

A NaN or infinite position or direction, or an all-zero rotation, throws `ArgumentException`. A negative or infinite shape size throws `ArgumentOutOfRangeException`.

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

Writes the nearest hits in distance order into the supplied array and returns the count written. Read only the first count elements. A full buffer can omit more distant hits. Reuse the array for frequent queries. Native query processing and reading object wrappers can still allocate. A null array throws `ArgumentNullException`.

## Linecast

`static bool Linecast(Vector3 start, Vector3 end, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

`static bool Linecast(Vector3 start, Vector3 end, out RaycastHit hitInfo, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

Tests the segment from start to end, including the endpoint. Returns true on a hit. The overload with `out RaycastHit` supplies the nearest hit.

## SphereCast

`static bool SphereCast(Vector3 origin, float radius, Vector3 direction, out RaycastHit hitInfo, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Moves a sphere through the scene and returns the first collider that it touches. Use it for thick rays, such as ground checks or a wide melee swing.

## SphereCastAll

`static RaycastHit[] SphereCastAll(Vector3 origin, float radius, Vector3 direction, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Moves a sphere like [SphereCast](#spherecast) and returns every collider on the way, nearest first. A miss returns an empty array.

## BoxCast

`static bool BoxCast(Vector3 center, Vector3 halfExtents, Vector3 direction, out RaycastHit hitInfo, Quaternion? rotation = null, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Moves a box through the scene and returns the first collider that it touches. The half extents are half of its width, height and depth.

## BoxCastAll

`static RaycastHit[] BoxCastAll(Vector3 center, Vector3 halfExtents, Vector3 direction, Quaternion? rotation = null, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Moves a box like [BoxCast](#boxcast) and returns every collider on the way, nearest first. A miss returns an empty array.

## CapsuleCast

`static bool CapsuleCast(Vector3 point1, Vector3 point2, float radius, Vector3 direction, out RaycastHit hitInfo, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Moves a capsule through the scene and returns the first collider that it touches. The two points are the centers of its round ends.

## CapsuleCastAll

`static RaycastHit[] CapsuleCastAll(Vector3 point1, Vector3 point2, float radius, Vector3 direction, float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Moves a capsule like [CapsuleCast](#capsulecast) and returns every collider on the way, nearest first. A miss returns an empty array.

## OverlapSphere

`static Collider[] OverlapSphere(Vector3 center, float radius, int layerMask = AllLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Returns every collider that touches the sphere. The result includes the caller's own colliders and has no particular order.

## OverlapBox

`static Collider[] OverlapBox(Vector3 center, Vector3 halfExtents, Quaternion? rotation = null, int layerMask = AllLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Returns every collider that touches the box. The half extents are half of its width, height and depth.

## OverlapCapsule

`static Collider[] OverlapCapsule(Vector3 point1, Vector3 point2, float radius, int layerMask = AllLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Returns every collider that touches the capsule. The two points are the centers of its round ends.

## CheckSphere

`static bool CheckSphere(Vector3 center, float radius, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Returns true when any collider touches the sphere.

## CheckBox

`static bool CheckBox(Vector3 center, Vector3 halfExtents, Quaternion? rotation = null, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Returns true when any collider touches the box.

## CheckCapsule

`static bool CheckCapsule(Vector3 point1, Vector3 point2, float radius, int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal)`

Returns true when any collider touches the capsule.

## Gravity

`static Vector3 Gravity { get; set; }`

Acceleration of falling bodies in metres per second squared. Defaults to (0, -9.81, 0). Set the starting value in [Project Settings](../Editor/Project-Settings.md#physics). A change lasts until Play stops.

## IgnoreLayerCollision

`static void IgnoreLayerCollision(int layer1, int layer2, bool ignore = true)`

Turns collisions between two layers off or on. Their objects also stop calling trigger callbacks for each other. Queries still find them. A layer outside 0 to 31 throws `InvalidOperationException`. Set the starting values in [Project Settings](../Editor/Project-Settings.md#physics). A change lasts until Play stops.

## GetIgnoreLayerCollision

`static bool GetIgnoreLayerCollision(int layer1, int layer2)`

Returns true when collisions between the two layers are off.

## QueriesHitTriggers

`static bool QueriesHitTriggers { get; set; }`

Controls the default treatment of triggers. Starts true for a new Play session. Set [QueryTriggerInteraction](QueryTriggerInteraction.md) to Ignore or Collide for a single call to override this flag.

## DefaultRaycastLayers

`const int DefaultRaycastLayers = ~IgnoreRaycastLayer`

Default mask of rays, lines, shape casts and the `Check` methods. Includes every layer except layer 2. The `Overlap` methods use [AllLayers](#alllayers) instead.

## IgnoreRaycastLayer

`const int IgnoreRaycastLayer = 1 << 2`

Mask containing only the reserved Ignore Raycast layer.

## AllLayers

`const int AllLayers = ~0`

Mask that includes all 32 layers. The default of the `Overlap` methods.

## See also

[Ray](Ray.md) · [RaycastHit](RaycastHit.md) · [LayerMask](LayerMask.md) · [Collider](Collider.md) · [Rigidbody](Rigidbody.md) · [CharacterController](CharacterController.md) · [Joint](Joint.md) · [Camera](Camera.md)
